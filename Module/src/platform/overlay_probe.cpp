

#include "port/vk_overlay.hpp"
#include "port/wl_clipboard.hpp"
#include "port/wl_input.hpp"

#include <imgui.h>

#include <dlfcn.h>
#include <link.h>
#include <execinfo.h>
#include <signal.h>
#include <ucontext.h>
#include <fcntl.h>
#include <sys/mman.h>

#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <unistd.h>

#include <sys/prctl.h>
namespace
{
int prctl_dumpable()
{
    return prctl(PR_GET_DUMPABLE, 0, 0, 0, 0);
}
namespace vo = ::sober::port::vk_overlay;
namespace wl = ::sober::port::wl_input;

std::atomic<bool> g_panel{false};
std::atomic<unsigned> g_keys{0};

bool probe_key_filter(uint32_t vk, uint32_t, bool down)
{
    if (down)
        g_keys.fetch_add(1, std::memory_order_relaxed);
    if (down && vk == 0x2D) 
    {
        const bool next = !g_panel.load();
        g_panel.store(next);
        wl::set_capture(next);
        return true;
    }
    return false;
}

bool probe_frame(const vo::FrameInfo& fi)
{
    static bool init = false;
    if (!init)
    {
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        init = true;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(fi.width), static_cast<float>(fi.height));
    io.DeltaTime = 1.0f / 60.0f;
    wl::set_ui_bounds(io.DisplaySize.x, io.DisplaySize.y);
    wl::UiEvent ev{};
    while (wl::poll_ui_event(ev))
    {
        if (ev.type == wl::UiEvent::MouseMove)
            io.AddMousePosEvent(ev.x, ev.y);
        else if (ev.type == wl::UiEvent::PointerLeave)
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        else if (ev.type == wl::UiEvent::MouseButton && ev.button < 5)
            io.AddMouseButtonEvent(ev.button, ev.down);
        else if (ev.type == wl::UiEvent::Wheel)
            io.AddMouseWheelEvent(ev.x, ev.y);
        else if (ev.type == wl::UiEvent::Text)
            io.AddInputCharactersUTF8(ev.text);
    }
    const bool panel = g_panel.load();
    io.MouseDrawCursor = panel && wl::status().pointerLocked;

    vo::new_frame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Once);
    ImGui::SetNextWindowBgAlpha(panel ? 0.92f : 0.55f);
    ImGui::Begin("Orion probe", nullptr,
                 panel ? ImGuiWindowFlags_AlwaysAutoResize
                       : ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    const auto st = wl::status();
    ImGui::Text("frame %llu  %ux%u  fmt %d  srgb %d", static_cast<unsigned long long>(fi.frame), fi.width, fi.height,
                fi.format, fi.srgb ? 1 : 0);
    ImGui::Text("input: hooked %d ptr %d kb %d rel %d focus %d inside %d locked %d", st.hooked, st.pointerBound,
                st.keyboardBound, st.relativeBound, st.keyboardFocus, st.pointerInside, st.pointerLocked);
    ImGui::Text("cursor %.0f,%.0f  keys seen %u  capture %d", st.x, st.y, g_keys.load(), wl::capture() ? 1 : 0);
    ImGui::TextUnformatted(panel ? "Insert: release input" : "Insert: capture input");
    if (panel)
    {
        static char buf[64] = "type here";
        ImGui::InputText("text", buf, sizeof(buf));
        static int clicks = 0;
        if (ImGui::Button("click me"))
            ++clicks;
        ImGui::SameLine();
        ImGui::Text("%d", clicks);
    }
    ImGui::End();
    ImGui::Render();
    return true;
}

void probe_log_loop()
{
    for (int i = 0; i < 36; ++i)
    {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const auto s = vo::stats();
        std::fprintf(stderr,
                     "[Sober][Probe] vk: layer=%d swapchain=%d drawn=%llu passthrough=%llu %ux%u err='%s' | %s\n",
                     s.layerActive, s.swapchain, static_cast<unsigned long long>(s.frames),
                     static_cast<unsigned long long>(s.passthrough), s.width, s.height, s.lastError.c_str(),
                     wl::describe().c_str());
        std::fflush(stderr);
        if (std::getenv("ORION_PROBE_CLIP"))
        {
            namespace cb = ::sober::port::wl_clipboard;
            std::string err, text;
            if (i == 1)
            {
                const std::string mark = "orion-probe-clip-" + std::to_string(getpid());
                const bool ok = cb::set_text(mark, &err);
                std::fprintf(stderr, "[Sober][Probe] clip set '%s' -> %d %s | %s\n", mark.c_str(), ok, err.c_str(),
                             cb::describe().c_str());
            }
            else if (i >= 2 && i <= 6)
            {
                const bool ok = cb::get_text(text, &err);
                std::fprintf(stderr, "[Sober][Probe] clip get -> %d '%.80s' %s | %s\n", ok, text.c_str(), err.c_str(),
                             cb::describe().c_str());
            }
            std::fflush(stderr);
        }
    }
}

#define PLOG(...)                                                                                                      \
    do                                                                                                                 \
    {                                                                                                                  \
        std::fprintf(stderr, "[Sober][Probe] " __VA_ARGS__);                                                           \
        std::fputc('\n', stderr);                                                                                      \
        std::fflush(stderr);                                                                                           \
    } while (0)

void probe_steps()
{
    
    std::this_thread::sleep_for(std::chrono::seconds(8));
    Dl_info di{};
    dladdr(reinterpret_cast<void*>(&probe_steps), &di);
    PLOG("step: self fname='%s' base=%p", di.dli_fname ? di.dli_fname : "?", di.dli_fbase);
    PLOG("step: dumpable=%d", prctl_dumpable());
    PLOG("step 1: mmap anon RW");
    void* a = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    PLOG("  -> %p errno=%d", a, a == MAP_FAILED ? errno : 0);
    PLOG("step 2: mprotect anon RW->RX");
    int r = a != MAP_FAILED ? mprotect(a, 4096, PROT_READ | PROT_EXEC) : -1;
    PLOG("  -> %d errno=%d", r, r ? errno : 0);
    PLOG("step 3: mmap anon RX");
    void* b = mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    PLOG("  -> %p errno=%d", b, b == MAP_FAILED ? errno : 0);
    PLOG("step 6: open /proc/self/mem");
    int fd = open("/proc/self/mem", O_RDWR | O_CLOEXEC);
    PLOG("  -> %d errno=%d", fd, fd < 0 ? errno : 0);
    if (fd >= 0)
        close(fd);
    PLOG("step 7: dlopen(self fname, RTLD_NOLOAD)");
    void* h = di.dli_fname ? dlopen(di.dli_fname, RTLD_NOW | RTLD_NOLOAD) : nullptr;
    PLOG("  -> %p", h);
    PLOG("step 8: dlopen(self fname, RTLD_NOW)");
    void* h2 = di.dli_fname ? dlopen(di.dli_fname, RTLD_NOW) : nullptr;
    PLOG("  -> %p %s", h2, h2 ? "" : dlerror());
    {
        struct link_map* lm = nullptr;
        Dl_info d2{};
        dladdr1(reinterpret_cast<void*>(&probe_steps), &d2, reinterpret_cast<void**>(&lm), RTLD_DL_LINKMAP);
        PLOG("step 8b: real link_map of self = %p", static_cast<void*>(lm));
        void* hb = dlopen("libroblox_module.so", RTLD_NOW | RTLD_LOCAL);
        PLOG("step 8c: dlopen(\"libroblox_module.so\") -> %p %s (match=%d)", hb, hb ? "" : dlerror(), hb == lm);
        if (hb)
            PLOG("step 8d: dlsym(OrionLayer_Negotiate...) via glibc -> %p",
                 dlsym(hb, "OrionLayer_NegotiateLoaderLayerInterfaceVersion"));
    }
    PLOG("step 9: dlopen(libvulkan.so.1)");
    void* h3 = dlopen("libvulkan.so.1", RTLD_NOW);
    PLOG("  -> %p", h3);
    PLOG("step 10: dlopen(libz.so.1) (runtime lib, not yet loaded?)");
    void* h4 = dlopen("libz.so.1", RTLD_NOW);
    PLOG("  -> %p", h4);
    const char* extra = std::getenv("ORION_PROBE_DLOPEN");
    if (extra && *extra)
    {
        PLOG("step 11: dlopen(%s)", extra);
        void* h5 = dlopen(extra, RTLD_NOW);
        PLOG("  -> %p %s", h5, h5 ? "" : dlerror());
    }
    {
        struct Acc
        {
            int n = 0;
            int roblox = 0;
        } acc;
        dl_iterate_phdr(
            [](dl_phdr_info* info, size_t, void* p) -> int
            {
                auto* a = static_cast<Acc*>(p);
                ++a->n;
                if (info->dlpi_name && std::strstr(info->dlpi_name, "roblox"))
                {
                    ++a->roblox;
                    std::fprintf(stderr, "[Sober][Probe]   dl_iterate_phdr: '%s' addr=0x%lx\n", info->dlpi_name,
                                 static_cast<unsigned long>(info->dlpi_addr));
                }
                return 0;
            },
            &acc);
        PLOG("step 12: dl_iterate_phdr lists %d objects, %d with 'roblox' in the name", acc.n, acc.roblox);
    }
    PLOG("steps done");
}

struct sigaction g_prev[65];

void describe_pc(const char* what, void* pc)
{
    Dl_info d{};
    if (pc && dladdr(pc, &d) && d.dli_fname)
        std::fprintf(stderr, "[Sober][Probe]   %s %p = %s+0x%lx (%s)\n", what, pc, d.dli_fname,
                     static_cast<unsigned long>(reinterpret_cast<uintptr_t>(pc) - reinterpret_cast<uintptr_t>(d.dli_fbase)),
                     d.dli_sname ? d.dli_sname : "?");
    else
        std::fprintf(stderr, "[Sober][Probe]   %s %p (no module)\n", what, pc);
}

void dump_stack()
{
    void* frames[32];
    const int n = backtrace(frames, 32);
    for (int i = 0; i < n; ++i)
        describe_pc("#", frames[i]);
}

void on_fatal(int sig, siginfo_t* si, void* uc)
{
    auto* ctx = static_cast<ucontext_t*>(uc);
    void* pc = ctx ? reinterpret_cast<void*>(ctx->uc_mcontext.gregs[REG_RIP]) : nullptr;
    std::fprintf(stderr, "[Sober][Probe] FATAL signal %d code %d addr %p tid %d\n", sig, si ? si->si_code : 0,
                 si ? si->si_addr : nullptr, static_cast<int>(gettid()));
    describe_pc("pc", pc);
    dump_stack();
    std::fflush(stderr);
    const struct sigaction& prev = g_prev[sig];
    if (prev.sa_flags & SA_SIGINFO)
    {
        if (prev.sa_sigaction)
        {
            prev.sa_sigaction(sig, si, uc);
            return;
        }
    }
    else if (prev.sa_handler != SIG_DFL && prev.sa_handler != SIG_IGN)
    {
        prev.sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

void on_exit_trace()
{
    std::fprintf(stderr, "[Sober][Probe] process exiting via exit() on tid %d\n", static_cast<int>(gettid()));
    dump_stack();
    std::fflush(stderr);
}

__attribute__((constructor)) void probe_init()
{
    if (const char* tr = std::getenv("ORION_PROBE_TRACE"); tr && tr[0] == '1')
    {
        for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGTRAP})
        {
            struct sigaction sa{};
            sa.sa_sigaction = &on_fatal;
            sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
            sigemptyset(&sa.sa_mask);
            sigaction(sig, &sa, &g_prev[sig]);
        }
        std::atexit(&on_exit_trace);
    }
    if (const char* st = std::getenv("ORION_PROBE_STEPS"); st && st[0] == '1')
        std::thread(probe_steps).detach();
    const char* on = std::getenv("ORION_OVERLAY_PROBE");
    if (!on || std::strcmp(on, "1") != 0)
        return;
    wl::set_key_filter(&probe_key_filter);
    vo::set_frame_callback(&probe_frame);
    std::thread(probe_log_loop).detach();
    std::fprintf(stderr, "[Sober][Probe] armed (pid %d)\n", static_cast<int>(getpid()));
}
} 
