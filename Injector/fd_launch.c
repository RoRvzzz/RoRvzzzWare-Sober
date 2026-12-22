

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define APP_ID "org.vinegarhq.Sober"
#define PRELOAD_FD 200  
#define MAX_MODULE_SIZE (256u * 1024u * 1024u)

static int die(const char *what) {
    fprintf(stderr, "[fd_launch] %s: %s\n", what, strerror(errno));
    return 1;
}

static int is_elf(int fd) {
    unsigned char hdr[4];
    if (pread(fd, hdr, sizeof hdr, 0) != (ssize_t)sizeof hdr) return 0;
    return memcmp(hdr, "\x7f" "ELF", 4) == 0;
}

static int stage_module(const char *path, int use_memfd) {
    int src = open(path, O_RDONLY | O_CLOEXEC);
    if (src < 0) return -1;

    struct stat st;
    if (fstat(src, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (unsigned long long)st.st_size > MAX_MODULE_SIZE || !is_elf(src)) {
        fprintf(stderr, "[fd_launch] %s is not a regular ELF file of sane size\n", path);
        close(src);
        errno = EINVAL;
        return -1;
    }
    if (!use_memfd) return src;

#ifdef MFD_EXEC
    int mfd = memfd_create("rbx_module", MFD_CLOEXEC | MFD_EXEC);
    if (mfd < 0 && errno == EINVAL)  
        mfd = memfd_create("rbx_module", MFD_CLOEXEC);
#else
    int mfd = memfd_create("rbx_module", MFD_CLOEXEC);
#endif
    if (mfd < 0) {
        fprintf(stderr, "[fd_launch] memfd_create failed (%s), using file fd\n", strerror(errno));
        return src;
    }

    off_t off = 0;
    while (off < st.st_size) {
        ssize_t n = sendfile(mfd, src, &off, (size_t)(st.st_size - off));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            fprintf(stderr, "[fd_launch] copy into memfd failed, using file fd\n");
            close(mfd);
            return src;
        }
    }
    close(src);
    return mfd;
}

int main(int argc, char **argv) {
    int probe = 0, use_memfd = 0, argi = 1;
    while (argi < argc && argv[argi][0] == '-' && argv[argi][1] == '-' && argv[argi][2]) {
        if (strcmp(argv[argi], "--probe") == 0) probe = 1;
        else if (strcmp(argv[argi], "--memfd") == 0) use_memfd = 1;
        else break;
        argi++;
    }
    if (argi >= argc) {
        fprintf(stderr, "usage: %s [--probe] [--memfd] <module.so> [-- <sober args...>]\n", argv[0]);
        return 2;
    }
    const char *module = argv[argi++];
    if (argi < argc && strcmp(argv[argi], "--") == 0) argi++;

    int mod_fd = stage_module(module, use_memfd);
    if (mod_fd < 0) return die("stage module");

    char env_preload[64];
    snprintf(env_preload, sizeof env_preload, "--env=LD_PRELOAD=/proc/self/fd/%d", PRELOAD_FD);

    
    int extra = argc - argi;
    char **av = calloc((size_t)(extra + 16), sizeof *av);
    if (!av) return die("calloc");
    int n = 0;
    av[n++] = "flatpak";
    av[n++] = "run";
    av[n++] = "--die-with-parent";
    av[n++] = "--unset-env=LD_PRELOAD";
    av[n++] = env_preload;
    if (probe) av[n++] = "--command=true";
    av[n++] = APP_ID;
    for (int i = argi; i < argc; i++) av[n++] = argv[i];
    av[n] = NULL;

    
    unsetenv("LD_PRELOAD");

    pid_t parent = getpid();
    pid_t pid = fork();
    if (pid < 0) return die("fork");

    if (pid == 0) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0) _exit(die("prctl"));
        if (getppid() != parent) _exit(1);  
        setpgid(0, 0);

        
        if (mod_fd != PRELOAD_FD) {
            if (dup2(mod_fd, PRELOAD_FD) < 0) _exit(die("dup2"));
            close(mod_fd);
        } else if (fcntl(PRELOAD_FD, F_SETFD, 0) != 0) {
            _exit(die("fcntl F_SETFD"));
        }

        fprintf(stderr, "[fd_launch] exec flatpak, LD_PRELOAD=/proc/self/fd/%d%s\n",
                PRELOAD_FD, probe ? " (probe)" : "");
        execvp(av[0], av);
        _exit(die("execvp flatpak"));
    }

    close(mod_fd);
    free(av);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return die("waitpid");
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}
