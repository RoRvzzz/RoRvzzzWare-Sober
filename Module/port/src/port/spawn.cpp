#include "port/spawn.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <future>
#include <mutex>
#include <set>
#include <thread>

namespace sober::port
{
namespace
{
struct Request
{
    std::string path;
    std::vector<std::string> args;
    std::promise<std::pair<pid_t, int>> result;
};

std::mutex g_mu;
std::condition_variable g_cv;
std::deque<Request*> g_queue;
std::set<pid_t> g_live;
bool g_started = false;

pid_t DoSpawn(const Request& r, int& err)
{
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(r.path.c_str()));
    for (const auto& a : r.args)
        argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t parent = ::getpid();

    int pipefd[2];
    if (::pipe2(pipefd, O_CLOEXEC) != 0)
    {
        err = errno;
        return -1;
    }
    const pid_t pid = ::fork();
    if (pid < 0)
    {
        err = errno;
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return -1;
    }
    if (pid == 0)
    {
        
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (::getppid() != parent)
            ::_exit(127);
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0)
        {
            ::dup2(devnull, 0);
            ::dup2(devnull, 1);
            ::dup2(devnull, 2);
        }
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::execv(r.path.c_str(), argv.data());
        const int e = errno;
        if (::write(pipefd[1], &e, sizeof(e)) < 0)
        {
        }
        ::_exit(127);
    }
    ::close(pipefd[1]);
    int childErr = 0;
    ssize_t n;
    do
        n = ::read(pipefd[0], &childErr, sizeof(childErr));
    while (n < 0 && errno == EINTR);
    ::close(pipefd[0]);
    if (n == static_cast<ssize_t>(sizeof(childErr)))
    {
        ::waitpid(pid, nullptr, 0);
        err = childErr;
        return -1;
    }
    return pid;
}

void SpawnerThread()
{
    for (;;)
    {
        Request* req = nullptr;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            g_cv.wait_for(lk, std::chrono::milliseconds(250), [] { return !g_queue.empty(); });
            if (!g_queue.empty())
            {
                req = g_queue.front();
                g_queue.pop_front();
            }
        }
        if (req)
        {
            int err = 0;
            const pid_t pid = DoSpawn(*req, err);
            if (pid > 0)
            {
                std::lock_guard<std::mutex> lk(g_mu);
                g_live.insert(pid);
            }
            req->result.set_value({pid, err});
        }
        
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto it = g_live.begin(); it != g_live.end();)
        {
            if (::waitpid(*it, nullptr, WNOHANG) == *it)
                it = g_live.erase(it);
            else
                ++it;
        }
    }
}
} 

pid_t spawn_bound(const std::string& path, const std::vector<std::string>& args, std::string& error)
{
    Request req{path, args, {}};
    auto fut = req.result.get_future();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_started)
        {
            std::thread(SpawnerThread).detach();
            g_started = true;
        }
        g_queue.push_back(&req);
    }
    g_cv.notify_one();
    const auto [pid, err] = fut.get();
    if (pid < 0)
        error = std::strerror(err);
    return pid;
}

bool child_alive(pid_t pid)
{
    if (pid <= 0)
        return false;
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_live.count(pid))
        return false;
    if (::waitpid(pid, nullptr, WNOHANG) == pid)
    {
        g_live.erase(pid);
        return false;
    }
    return true;
}

void child_kill(pid_t pid, int graceMs)
{
    if (!child_alive(pid))
        return;
    ::kill(pid, SIGTERM);
    for (int waited = 0; waited < graceMs; waited += 25)
    {
        if (!child_alive(pid))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ::kill(pid, SIGKILL);
}
} 
