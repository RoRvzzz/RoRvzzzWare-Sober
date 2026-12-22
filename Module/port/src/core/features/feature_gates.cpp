#include "core/features/feature_gates.hpp"

#include "port/paths.hpp"

#include <chrono>
#include <cstdio>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace FeatureGates
{
namespace
{
bool MarkerPresent(const char* name)
{
    return sober::port::file_exists(sober::port::data_path(name));
}

uint64_t NowMs()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

struct PolledMarker
{
    std::atomic<bool> present{false};
    std::atomic<uint64_t> lastPollTick{0};
};

PolledMarker& LogsMarker()
{
    static PolledMarker marker;
    return marker;
}

PolledMarker& InternalUIMarker()
{
    static PolledMarker marker;
    return marker;
}

PolledMarker& AutoUpdateMarker()
{
    static PolledMarker marker;
    return marker;
}

PolledMarker& AutoExecMarker()
{
    static PolledMarker marker;
    return marker;
}

bool PollMarker(PolledMarker& marker, const char* name)
{
    const uint64_t now = NowMs();
    uint64_t last = marker.lastPollTick.load(std::memory_order_acquire);
    if (now - last >= 500 && marker.lastPollTick.compare_exchange_strong(last, now, std::memory_order_acq_rel))
        marker.present.store(MarkerPresent(name), std::memory_order_release);
    return marker.present.load(std::memory_order_acquire);
}

void UpdatePolledMarker(PolledMarker& marker, bool present)
{
    marker.present.store(present, std::memory_order_release);
    marker.lastPollTick.store(NowMs(), std::memory_order_release);
}

void SetMarkerPresent(const char* name, bool present)
{
    sober::port::make_dirs(sober::port::data_dir());
    const std::string path = sober::port::data_path(name);
    if (!present)
    {
        ::unlink(path.c_str());
        return;
    }
    if (FILE* f = std::fopen(path.c_str(), "ab"))
        std::fclose(f);
}
} 

bool OthEnabled()
{
    return !MarkerPresent("oth.off");
}

bool RaknetEnabled()
{
    return !MarkerPresent("raknet.off");
}

bool Logs()
{
    return PollMarker(LogsMarker(), "logs.on");
}

bool InternalUI()
{
    return !PollMarker(InternalUIMarker(), "internal-ui.off");
}

bool AutoUpdateEnabled()
{
    return PollMarker(AutoUpdateMarker(), "auto-update.on");
}

bool AutoExecEnabled()
{
    return !PollMarker(AutoExecMarker(), "autoexec.off");
}

void SetOthEnabled(bool enabled)
{
    SetMarkerPresent("oth.off", !enabled);
}

void SetRaknetEnabled(bool enabled)
{
    SetMarkerPresent("raknet.off", !enabled);
}

void SetLogsEnabled(bool enabled)
{
    SetMarkerPresent("logs.on", enabled);
    UpdatePolledMarker(LogsMarker(), enabled);
}

void SetInternalUIEnabled(bool enabled)
{
    SetMarkerPresent("internal-ui.off", !enabled);
    UpdatePolledMarker(InternalUIMarker(), !enabled);
}

void SetAutoUpdateEnabled(bool enabled)
{
    SetMarkerPresent("auto-update.on", enabled);
    UpdatePolledMarker(AutoUpdateMarker(), enabled);
}

void SetAutoExecEnabled(bool enabled)
{
    SetMarkerPresent("autoexec.off", !enabled);
    UpdatePolledMarker(AutoExecMarker(), !enabled);
}
} 
