#include "port/wl_clipboard.hpp"

#include "port/wl_input.hpp"

#include <wayland-client.h>

#include "port/proto/ext-data-control-v1-client.h"

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace sober::port::wl_clipboard
{
namespace
{
constexpr const char* kTextMimes[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TEXT", "STRING"};
constexpr size_t kMaxText = 16u << 20;

std::mutex g_mu; 
bool g_initTried = false;
bool g_ready = false;
std::string g_initError;
wl_display* g_display = nullptr;
wl_event_queue* g_queue = nullptr;
wl_registry* g_registry = nullptr;
wl_data_device_manager* g_manager = nullptr;
uint32_t g_managerVersion = 0;
wl_data_device* g_device = nullptr;

ext_data_control_manager_v1* g_dcManager = nullptr;
ext_data_control_device_v1* g_dcDevice = nullptr;
bool g_dcFinished = false;
void* g_selection = nullptr;                      
std::map<void*, std::vector<std::string>> g_offerMimes;
void* g_source = nullptr;                         
std::string g_sourceText;
std::atomic<bool> g_pumpRun{false};
std::atomic<unsigned> g_selEvents{0}, g_cancels{0}, g_sends{0};

void src_target(void*, wl_data_source*, const char*) {}
void src_send(void*, wl_data_source* src, const char*, int32_t fd)
{
    ++g_sends;
    std::string text;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (static_cast<void*>(src) == g_source)
            text = g_sourceText;
    }
    const int flags = fcntl(fd, F_GETFL);
    if (flags >= 0)
        fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
    size_t done = 0;
    while (done < text.size())
    {
        const ssize_t w = ::write(fd, text.data() + done, text.size() - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            break;
        done += static_cast<size_t>(w);
    }
    ::close(fd);
}
void src_cancelled(void*, wl_data_source* src)
{
    ++g_cancels;
    std::lock_guard<std::mutex> lock(g_mu);
    if (src == g_source)
    {
        g_source = nullptr;
        g_sourceText.clear();
    }
    wl_data_source_destroy(src);
}
void dc_src_send(void*, ext_data_control_source_v1* src, const char* mime, int32_t fd)
{
    src_send(nullptr, reinterpret_cast<wl_data_source*>(src), mime, fd);
}
void dc_src_cancelled(void*, ext_data_control_source_v1* src)
{
    ++g_cancels;
    std::lock_guard<std::mutex> lock(g_mu);
    if (static_cast<void*>(src) == g_source)
    {
        g_source = nullptr;
        g_sourceText.clear();
    }
    ext_data_control_source_v1_destroy(src);
}
const ext_data_control_source_v1_listener kDcSourceListener = {dc_src_send, dc_src_cancelled};
void src_dnd_drop_performed(void*, wl_data_source*) {}
void src_dnd_finished(void*, wl_data_source*) {}
void src_action(void*, wl_data_source*, uint32_t) {}
const wl_data_source_listener kSourceListener = {src_target,           src_send,         src_cancelled,
                                                 src_dnd_drop_performed, src_dnd_finished, src_action};

void offer_offer(void*, wl_data_offer* offer, const char* mime)
{
    std::lock_guard<std::mutex> lock(g_mu);
    g_offerMimes[offer].emplace_back(mime ? mime : "");
}
void offer_source_actions(void*, wl_data_offer*, uint32_t) {}
void offer_action(void*, wl_data_offer*, uint32_t) {}
const wl_data_offer_listener kOfferListener = {offer_offer, offer_source_actions, offer_action};

void destroy_offer(void* offer)
{
    if (g_dcManager)
        ext_data_control_offer_v1_destroy(static_cast<ext_data_control_offer_v1*>(offer));
    else
        wl_data_offer_destroy(static_cast<wl_data_offer*>(offer));
}

void forget_offer_locked(void* offer)
{
    if (!offer)
        return;
    g_offerMimes.erase(offer);
    destroy_offer(offer);
}

void on_selection(void* offer)
{
    ++g_selEvents;
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_selection && g_selection != offer)
        forget_offer_locked(g_selection);
    g_selection = offer;
    for (auto it = g_offerMimes.begin(); it != g_offerMimes.end();)
    {
        if (it->first != offer)
        {
            destroy_offer(it->first);
            it = g_offerMimes.erase(it);
        }
        else
            ++it;
    }
}

void dc_offer_offer(void*, ext_data_control_offer_v1* offer, const char* mime)
{
    std::lock_guard<std::mutex> lock(g_mu);
    g_offerMimes[offer].emplace_back(mime ? mime : "");
}
const ext_data_control_offer_v1_listener kDcOfferListener = {dc_offer_offer};
void dc_data_offer(void*, ext_data_control_device_v1*, ext_data_control_offer_v1* offer)
{
    ext_data_control_offer_v1_add_listener(offer, &kDcOfferListener, nullptr);
    std::lock_guard<std::mutex> lock(g_mu);
    g_offerMimes[offer];
}
void dc_selection(void*, ext_data_control_device_v1*, ext_data_control_offer_v1* offer)
{
    on_selection(offer);
}
void dc_finished(void*, ext_data_control_device_v1*)
{
    std::lock_guard<std::mutex> lock(g_mu);
    g_dcFinished = true; 
}
void dc_primary_selection(void*, ext_data_control_device_v1*, ext_data_control_offer_v1* offer)
{
    if (!offer)
        return;
    std::lock_guard<std::mutex> lock(g_mu);
    if (offer != g_selection)
    {
        g_offerMimes.erase(offer);
        ext_data_control_offer_v1_destroy(offer);
    }
}
const ext_data_control_device_v1_listener kDcDeviceListener = {dc_data_offer, dc_selection, dc_finished,
                                                               dc_primary_selection};

void dev_data_offer(void*, wl_data_device*, wl_data_offer* offer)
{
    wl_data_offer_add_listener(offer, &kOfferListener, nullptr);
    std::lock_guard<std::mutex> lock(g_mu);
    g_offerMimes[offer];
}
void dev_enter(void*, wl_data_device*, uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer*) {}
void dev_leave(void*, wl_data_device*) {}
void dev_motion(void*, wl_data_device*, uint32_t, wl_fixed_t, wl_fixed_t) {}
void dev_drop(void*, wl_data_device*) {}
void dev_selection(void*, wl_data_device*, wl_data_offer* offer)
{
    on_selection(offer);
}
const wl_data_device_listener kDeviceListener = {dev_data_offer, dev_enter, dev_leave,
                                                 dev_motion,     dev_drop,  dev_selection};

std::string g_dataGlobals; 
void reg_global(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version)
{
    if (iface && (std::strstr(iface, "data") || std::strstr(iface, "security")))
        g_dataGlobals += std::string(g_dataGlobals.empty() ? "" : " ") + iface + "@" + std::to_string(version);
    if (iface && !std::strcmp(iface, ext_data_control_manager_v1_interface.name) && !g_dcManager &&
        !std::getenv("ORION_CLIP_NO_DATA_CONTROL"))
    {
        g_dcManager = static_cast<ext_data_control_manager_v1*>(
            wl_registry_bind(reg, name, &ext_data_control_manager_v1_interface, 1));
        return;
    }
    if (iface && !std::strcmp(iface, wl_data_device_manager_interface.name) && !g_manager)
    {
        g_managerVersion = std::min<uint32_t>(version, 3);
        g_manager = static_cast<wl_data_device_manager*>(
            wl_registry_bind(reg, name, &wl_data_device_manager_interface, g_managerVersion));
    }
}
void reg_global_remove(void*, wl_registry*, uint32_t) {}
const wl_registry_listener kRegistryListener = {reg_global, reg_global_remove};

void pump()
{
    const int fd = wl_display_get_fd(g_display);
    while (g_pumpRun.load())
    {
        while (wl_display_prepare_read_queue(g_display, g_queue) != 0)
            wl_display_dispatch_queue_pending(g_display, g_queue);
        wl_display_flush(g_display);
        pollfd p{fd, POLLIN, 0};
        const int r = ::poll(&p, 1, 200);
        if (r > 0 && (p.revents & POLLIN))
        {
            if (wl_display_read_events(g_display) != 0)
                break; 
        }
        else
            wl_display_cancel_read(g_display);
        if (wl_display_dispatch_queue_pending(g_display, g_queue) < 0)
            break;
    }
}

bool ensure_init(std::string& err)
{
    std::unique_lock<std::mutex> lock(g_mu);
    if (g_ready)
        return true;
    const auto conn = wl_input::connection();
    if (!conn.display || !conn.seat)
    {
        err = !conn.display ? "the game's wl_display has not been seen yet" : "the game's wl_seat has not been seen yet";
        return false; 
    }
    if (g_initTried)
    {
        err = g_initError;
        return false;
    }
    g_initTried = true;
    g_display = static_cast<wl_display*>(conn.display);
    g_queue = wl_display_create_queue(g_display);
    auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(g_display));
    if (!g_queue || !wrapper)
    {
        g_initError = err = "wl_display_create_queue/wrapper failed";
        return false;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), g_queue);
    g_registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    wl_registry_add_listener(g_registry, &kRegistryListener, nullptr);
    lock.unlock(); 
    const int rt = wl_display_roundtrip_queue(g_display, g_queue);
    lock.lock();
    if (rt < 0 || (!g_manager && !g_dcManager))
    {
        g_initError = err = rt < 0 ? "registry roundtrip failed" : "compositor has no data device manager";
        return false;
    }
    if (g_dcManager)
    {
        g_dcDevice = ext_data_control_manager_v1_get_data_device(g_dcManager, static_cast<wl_seat*>(conn.seat));
        ext_data_control_device_v1_add_listener(g_dcDevice, &kDcDeviceListener, nullptr);
    }
    else
    {
        g_device = wl_data_device_manager_get_data_device(g_manager, static_cast<wl_seat*>(conn.seat));
        wl_data_device_add_listener(g_device, &kDeviceListener, nullptr);
    }
    g_ready = true;
    g_pumpRun = true;
    std::thread(pump).detach();
    return true;
}

std::mutex g_tapMu;
std::map<void*, void* const*> g_gameImpl;                
std::map<void*, std::vector<std::string>> g_tapMimes;    
void* g_tapSelection = nullptr;                          
std::atomic<unsigned> g_tapSel{0};

template <typename Fn> Fn GameFn(void* proxy, int index)
{
    std::lock_guard<std::mutex> lock(g_tapMu);
    auto it = g_gameImpl.find(proxy);
    return it == g_gameImpl.end() ? nullptr : reinterpret_cast<Fn>(it->second[index]);
}

void tap_offer_offer(void* data, wl_data_offer* offer, const char* mime)
{
    {
        std::lock_guard<std::mutex> lock(g_tapMu);
        auto it = g_tapMimes.find(offer);
        if (it != g_tapMimes.end() && it->second.size() < 64)
            it->second.emplace_back(mime ? mime : "");
    }
    if (auto f = GameFn<void (*)(void*, wl_data_offer*, const char*)>(offer, 0))
        f(data, offer, mime);
}
void tap_offer_source_actions(void* data, wl_data_offer* offer, uint32_t a)
{
    if (auto f = GameFn<void (*)(void*, wl_data_offer*, uint32_t)>(offer, 1))
        f(data, offer, a);
}
void tap_offer_action(void* data, wl_data_offer* offer, uint32_t a)
{
    if (auto f = GameFn<void (*)(void*, wl_data_offer*, uint32_t)>(offer, 2))
        f(data, offer, a);
}
void* const kTapOfferTable[] = {reinterpret_cast<void*>(&tap_offer_offer),
                                reinterpret_cast<void*>(&tap_offer_source_actions),
                                reinterpret_cast<void*>(&tap_offer_action)};

void tap_dev_data_offer(void* data, wl_data_device* dev, wl_data_offer* offer)
{
    if (offer)
    {
        std::lock_guard<std::mutex> lock(g_tapMu);
        g_tapMimes[offer]; 
    }
    if (auto f = GameFn<void (*)(void*, wl_data_device*, wl_data_offer*)>(dev, 0))
        f(data, dev, offer);
}
void tap_dev_enter(void* data, wl_data_device* dev, uint32_t serial, wl_surface* surf, wl_fixed_t x, wl_fixed_t y,
                   wl_data_offer* offer)
{
    if (auto f = GameFn<void (*)(void*, wl_data_device*, uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t,
                                 wl_data_offer*)>(dev, 1))
        f(data, dev, serial, surf, x, y, offer);
}
void tap_dev_leave(void* data, wl_data_device* dev)
{
    if (auto f = GameFn<void (*)(void*, wl_data_device*)>(dev, 2))
        f(data, dev);
}
void tap_dev_motion(void* data, wl_data_device* dev, uint32_t t, wl_fixed_t x, wl_fixed_t y)
{
    if (auto f = GameFn<void (*)(void*, wl_data_device*, uint32_t, wl_fixed_t, wl_fixed_t)>(dev, 3))
        f(data, dev, t, x, y);
}
void tap_dev_drop(void* data, wl_data_device* dev)
{
    if (auto f = GameFn<void (*)(void*, wl_data_device*)>(dev, 4))
        f(data, dev);
}
void tap_dev_selection(void* data, wl_data_device* dev, wl_data_offer* offer)
{
    ++g_tapSel;
    {
        std::lock_guard<std::mutex> lock(g_tapMu);
        g_tapSelection = offer;
    }
    if (auto f = GameFn<void (*)(void*, wl_data_device*, wl_data_offer*)>(dev, 5))
        f(data, dev, offer);
}
void* const kTapDeviceTable[] = {
    reinterpret_cast<void*>(&tap_dev_data_offer), reinterpret_cast<void*>(&tap_dev_enter),
    reinterpret_cast<void*>(&tap_dev_leave),      reinterpret_cast<void*>(&tap_dev_motion),
    reinterpret_cast<void*>(&tap_dev_drop),       reinterpret_cast<void*>(&tap_dev_selection)};

bool is_own_table(const void* impl)
{
    return impl == &kDeviceListener || impl == &kOfferListener || impl == &kSourceListener ||
           impl == &kDcDeviceListener || impl == &kDcOfferListener || impl == &kDcSourceListener ||
           impl == &kRegistryListener;
}
} 

void* const* tap_listener(void* proxy, const char* cls, void* const* impl)
{
    if (!proxy || !cls || !impl || is_own_table(impl))
        return nullptr;
    const bool device = !std::strcmp(cls, "wl_data_device");
    const bool offer = !device && !std::strcmp(cls, "wl_data_offer");
    if (!device && !offer)
        return nullptr;
    std::lock_guard<std::mutex> lock(g_tapMu);
    if (offer && !g_tapMimes.count(proxy))
        return nullptr; 
    g_gameImpl[proxy] = impl;
    return device ? kTapDeviceTable : kTapOfferTable;
}

void on_proxy_destroy(void* proxy)
{
    std::lock_guard<std::mutex> lock(g_tapMu);
    if (g_gameImpl.empty() && g_tapMimes.empty())
        return;
    g_gameImpl.erase(proxy);
    g_tapMimes.erase(proxy);
    if (proxy == g_tapSelection)
        g_tapSelection = nullptr;
}

void start()
{
    static std::atomic<bool> once{false};
    if (once.exchange(true))
        return;
    
    
    std::thread([] {
        for (int i = 0; i < 1200; ++i) 
        {
            std::string err;
            if (ensure_init(err))
                return;
            {
                std::lock_guard<std::mutex> lock(g_mu);
                if (g_initTried)
                    return; 
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    }).detach();
}

bool set_text(const std::string& utf8, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (utf8.size() > kMaxText)
    {
        err = "text too large";
        return false;
    }
    if (!ensure_init(err))
        return false;
    if (g_dcManager)
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_dcFinished)
        {
            err = "data-control device finished";
            return false;
        }
        ext_data_control_source_v1* src = ext_data_control_manager_v1_create_data_source(g_dcManager);
        if (!src)
        {
            err = "create_data_source failed";
            return false;
        }
        ext_data_control_source_v1_add_listener(src, &kDcSourceListener, nullptr);
        for (const char* m : kTextMimes)
            ext_data_control_source_v1_offer(src, m);
        if (g_source)
            ext_data_control_source_v1_destroy(static_cast<ext_data_control_source_v1*>(g_source));
        g_source = src;
        g_sourceText = utf8;
        ext_data_control_device_v1_set_selection(g_dcDevice, src);
        wl_display_flush(g_display);
        return true;
    }
    const uint32_t serial = wl_input::connection().serial;
    if (serial == 0)
    {
        err = "no input serial yet (the game has not received input)";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mu);
    wl_data_source* src = wl_data_device_manager_create_data_source(g_manager);
    if (!src)
    {
        err = "create_data_source failed";
        return false;
    }
    wl_data_source_add_listener(src, &kSourceListener, nullptr);
    for (const char* m : kTextMimes)
        wl_data_source_offer(src, m);
    if (g_source)
        wl_data_source_destroy(static_cast<wl_data_source*>(g_source));
    g_source = src;
    g_sourceText = utf8;
    wl_data_device_set_selection(g_device, src, serial);
    wl_display_flush(g_display);
    return true;
}

bool get_text(std::string& out, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    out.clear();
    if (!ensure_init(err))
        return false;
    int fds[2] = {-1, -1};
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_source)
        {
            out = g_sourceText;
            return true;
        }
        if (!g_selection && !g_dcManager)
        {
            
            std::lock_guard<std::mutex> tap(g_tapMu);
            if (g_tapSelection)
            {
                const auto& mimes = g_tapMimes[g_tapSelection];
                const char* pick = nullptr;
                for (const char* want : kTextMimes)
                    if (std::find(mimes.begin(), mimes.end(), want) != mimes.end())
                    {
                        pick = want;
                        break;
                    }
                if (!pick)
                {
                    err = "the selection has no text type";
                    return false;
                }
                if (::pipe2(fds, O_CLOEXEC) != 0)
                {
                    err = std::string("pipe: ") + std::strerror(errno);
                    return false;
                }
                wl_data_offer_receive(static_cast<wl_data_offer*>(g_tapSelection), pick, fds[1]);
            }
        }
        if (fds[0] < 0 && !g_selection)
        {
            err = "no selection offered to the game (empty clipboard, or the game is not focused)";
            return false;
        }
    }
    if (fds[0] < 0)
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (!g_selection)
        {
            err = "selection went away";
            return false;
        }
        const auto& mimes = g_offerMimes[g_selection];
        const char* pick = nullptr;
        for (const char* want : kTextMimes)
            if (std::find(mimes.begin(), mimes.end(), want) != mimes.end())
            {
                pick = want;
                break;
            }
        if (!pick)
        {
            err = "the selection has no text type";
            return false;
        }
        if (::pipe2(fds, O_CLOEXEC) != 0)
        {
            err = std::string("pipe: ") + std::strerror(errno);
            return false;
        }
        if (g_dcManager)
            ext_data_control_offer_v1_receive(static_cast<ext_data_control_offer_v1*>(g_selection), pick, fds[1]);
        else
            wl_data_offer_receive(static_cast<wl_data_offer*>(g_selection), pick, fds[1]);
    }
    ::close(fds[1]);
    wl_display_flush(g_display);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    char buf[4096];
    bool ok = true;
    for (;;)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (left.count() <= 0)
        {
            err = "timed out reading the selection";
            ok = false;
            break;
        }
        pollfd p{fds[0], POLLIN, 0};
        const int r = ::poll(&p, 1, static_cast<int>(left.count()));
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            continue;
        const ssize_t n = ::read(fds[0], buf, sizeof(buf));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break; 
        if (out.size() + static_cast<size_t>(n) > kMaxText)
        {
            err = "selection too large";
            ok = false;
            break;
        }
        out.append(buf, static_cast<size_t>(n));
    }
    ::close(fds[0]);
    return ok;
}

std::string describe()
{
    std::lock_guard<std::mutex> lock(g_mu);
    std::string s = g_ready ? (g_dcManager ? "ready (ext-data-control)" : "ready (wl_data_device)")
                            : (g_initTried ? "failed: " + g_initError : "not started");
    s += g_source ? ", owns selection" : (g_selection ? ", selection offered" : ", no selection");
    s += ", globals [" + g_dataGlobals + "]";
    {
        std::lock_guard<std::mutex> tap(g_tapMu);
        s += ", game device " + std::string(g_gameImpl.empty() ? "untapped" : "tapped") +
             (g_tapSelection ? " (selection)" : "") + " tapsel=" + std::to_string(g_tapSel.load());
    }
    s += ", events sel=" + std::to_string(g_selEvents.load()) + " cancel=" + std::to_string(g_cancels.load()) +
         " send=" + std::to_string(g_sends.load());
    return s;
}
} 
