#include "core/diagnostics/log.hpp"

#include "core/features/feature_gates.hpp"

#include "port/paths.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <mutex>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace
{
constexpr uint32_t RgbaU32(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(a) << 24);
}

constexpr off_t kMaxLogBytes = 5 * 1024 * 1024;

int ClampFormattedLength(int formatted, size_t bufferSize)
{
    if (formatted <= 0 || bufferSize == 0)
        return 0;
    const int maxLength = static_cast<int>(bufferSize - 1);
    return formatted > maxLength ? maxLength : formatted;
}

unsigned long Tid()
{
    return static_cast<unsigned long>(::syscall(SYS_gettid));
}

bool MirrorStderr()
{
    static const bool on = [] {
        const char* v = std::getenv("ORION_LOG_STDERR");
        return v && *v && *v != '0';
    }();
    return on;
}

struct LogFileState
{
    std::mutex lock;
    int fd = -1;
    std::string path;
    std::string prevPath;
    bool initialized = false;
    bool bannerWritten = false;
};

std::atomic<uint8_t>& LevelStorage()
{
#ifdef _DEBUG
    static std::atomic<uint8_t> level{static_cast<uint8_t>(LogLevel::Trace)};
#else
    static std::atomic<uint8_t> level{static_cast<uint8_t>(LogLevel::Info)};
#endif
    return level;
}

int OpenLog(const std::string& path, bool truncate)
{
    const int flags = O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | (truncate ? O_TRUNC : 0);
    return ::open(path.c_str(), flags, 0644);
}

LogFileState& GetState()
{
    static LogFileState* state = [] {
        auto* st = new LogFileState(); 
        st->path = sober::port::data_path("Logs.log");
        st->prevPath = sober::port::data_path("Logs.prev.log");
        st->fd = OpenLog(st->path, false);
        return st;
    }();
    return *state;
}

void WriteAll(int fd, const char* p, size_t n)
{
    while (n > 0)
    {
        const ssize_t w = ::write(fd, p, n);
        if (w < 0)
        {
            if (errno == EINTR)
                continue;
            return;
        }
        p += w;
        n -= static_cast<size_t>(w);
    }
}

void RotateIfNeededLocked(LogFileState& state)
{
    if (state.fd < 0 || state.path.empty())
        return;
    struct stat st{};
    if (::fstat(state.fd, &st) != 0 || st.st_size < kMaxLogBytes)
        return;
    ::close(state.fd);
    ::rename(state.path.c_str(), state.prevPath.c_str());
    state.fd = OpenLog(state.path, true);
}
} 

LogManager log_mgr;

void LogManager::add_log(const std::string& msg, uint32_t color)
{
    std::lock_guard<std::mutex> lk(mtx);
    entries.push_back({msg, color, true});
    version.fetch_add(1, std::memory_order_relaxed);
    if (entries.size() > 5000)
        entries.erase(entries.begin(), entries.begin() + 1000);
}

void LogManager::clear_log_info()
{
    std::lock_guard<std::mutex> lk(mtx);
    entries.clear();
    version.fetch_add(1, std::memory_order_relaxed);
}

std::shared_ptr<const std::vector<LogEntry>> LogManager::snapshot()
{
    std::lock_guard<std::mutex> lk(mtx);
    const uint64_t current = version.load(std::memory_order_relaxed);
    if (!cached || current != cached_version)
    {
        cached = std::make_shared<const std::vector<LogEntry>>(entries);
        cached_version = current;
    }
    return cached;
}

const char* LogLevelToString(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "TRACE";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warn:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Fatal:
        return "FATAL";
    default:
        return "OFF";
    }
}

uint32_t LogLevelColor(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return RgbaU32(150, 150, 150, 255);
    case LogLevel::Debug:
        return RgbaU32(100, 200, 255, 255);
    case LogLevel::Info:
        return RgbaU32(220, 240, 220, 255);
    case LogLevel::Warn:
        return RgbaU32(255, 200, 80, 255);
    case LogLevel::Error:
        return RgbaU32(255, 95, 95, 255);
    case LogLevel::Fatal:
        return RgbaU32(255, 45, 85, 255);
    default:
        return RgbaU32(255, 255, 255, 255);
    }
}

namespace LogFile
{
void SetLevel(LogLevel level)
{
    LevelStorage().store(static_cast<uint8_t>(level), std::memory_order_relaxed);
}

LogLevel GetLevel()
{
    return static_cast<LogLevel>(LevelStorage().load(std::memory_order_relaxed));
}

bool Enabled()
{
    return FeatureGates::Logs();
}

bool ShouldLog(LogLevel level)
{
    return Enabled() && static_cast<uint8_t>(level) >= LevelStorage().load(std::memory_order_relaxed) &&
           level != LogLevel::Off;
}

void Write(const char* text, int length)
{
    if (!text || length <= 0 || !Enabled())
        return;

    if (MirrorStderr())
        WriteAll(STDERR_FILENO, text, static_cast<size_t>(length));

    LogFileState& state = GetState();
    std::lock_guard<std::mutex> lk(state.lock);
    RotateIfNeededLocked(state);
    if (state.fd < 0)
        return;
    if (!state.bannerWritten)
    {
        char ts[32]{};
        FormatTimestamp(ts, sizeof(ts));
        char banner[256]{};
        const int bannerLen =
            snprintf(banner, sizeof(banner), "\n=== Session Start %s | PID=%ld ===\n", ts, static_cast<long>(::getpid()));
        WriteAll(state.fd, banner, static_cast<size_t>(ClampFormattedLength(bannerLen, sizeof(banner))));
        state.bannerWritten = true;
    }
    WriteAll(state.fd, text, static_cast<size_t>(length));
}

void FormatTimestamp(char* buf, size_t bufSize)
{
    timespec ts{};
    ::clock_gettime(CLOCK_REALTIME, &ts);
    tm lt{};
    ::localtime_r(&ts.tv_sec, &lt);
    snprintf(buf, bufSize, "%04d-%02d-%02d %02d:%02d:%02d.%03ld", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
             lt.tm_hour, lt.tm_min, lt.tm_sec, ts.tv_nsec / 1000000L);
}

void Init()
{
    if (!Enabled())
        return;
    LogFileState& state = GetState();
    std::lock_guard<std::mutex> lk(state.lock);
    state.initialized = true;
    
}

const char* Path()
{
    return GetState().path.c_str();
}

void Call(const char* name)
{
    if (!name || !ShouldLog(LogLevel::Trace))
        return;

    char ts[32]{};
    FormatTimestamp(ts, sizeof(ts));
    char line[576]{};
    const int length =
        snprintf(line, sizeof(line), "[%s] [TID:%04lu] [TRACE] CALL %s\n", ts, Tid(), name);
    Write(line, ClampFormattedLength(length, sizeof(line)));
}

void Message(const char* source, const char* text)
{
    if (!text)
        return;

    char ts[32]{};
    FormatTimestamp(ts, sizeof(ts));
    char line[2400]{};
    const int length = snprintf(line, sizeof(line), "[%s] [TID:%04lu] [%s] %s\n", ts, Tid(),
                                source ? source : "log", text);
    Write(line, ClampFormattedLength(length, sizeof(line)));
}
} 

void Log_Level(LogLevel level, const char* source, const char* fmt, ...)
{
    if (!LogFile::ShouldLog(level))
        return;

    char msg[2048]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    char ts[32]{};
    LogFile::FormatTimestamp(ts, sizeof(ts));
    const unsigned long tid = Tid();
    const char* lvl = LogLevelToString(level);
    const char* src = source ? source : "log";

    char full[2400]{};
    const int formatted = snprintf(full, sizeof(full), "[%s] [TID:%04lu] [%s] [%s] %s\n", ts, tid, lvl, src, msg);
    const int len = ClampFormattedLength(formatted, sizeof(full));

    log_mgr.add_log(full, LogLevelColor(level));
    LogFile::Write(full, len);
}

void Log_Internal(const char* source, const char* fmt, ...)
{
    if (!LogFile::ShouldLog(LogLevel::Info))
        return;

    char msg[2048]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    Log_Level(LogLevel::Info, source, "%s", msg);
}

void Log_Hex(LogLevel level, const char* source, const char* label, const void* data, size_t size)
{
    if (!LogFile::ShouldLog(level) || !data || size == 0)
        return;

    const auto* bytes = static_cast<const uint8_t*>(data);
    const size_t capped = size > 512 ? 512 : size;
    Log_Level(level, source, "%s (%zu bytes%s):", label ? label : "hexdump", size, size > 512 ? ", truncated" : "");

    for (size_t off = 0; off < capped; off += 16)
    {
        char hex[64]{};
        char asc[20]{};
        size_t hpos = 0;
        size_t apos = 0;
        for (size_t i = 0; i < 16; ++i)
        {
            if (off + i < capped)
            {
                const uint8_t b = bytes[off + i];
                hpos += static_cast<size_t>(snprintf(hex + hpos, sizeof(hex) - hpos, "%02X ", b));
                asc[apos++] = (b >= 32 && b < 127) ? static_cast<char>(b) : '.';
            }
            else
            {
                hpos += static_cast<size_t>(snprintf(hex + hpos, sizeof(hex) - hpos, "   "));
            }
        }
        asc[apos] = '\0';
        Log_Level(level, source, "  %04zX: %-48s |%s|", off, hex, asc);
    }
}

ScopedLog::ScopedLog(const char* fn) : func(fn)
{
    if (LogFile::ShouldLog(LogLevel::Trace))
        Log_Level(LogLevel::Trace, "Scope", "-> %s", func);
}

ScopedLog::~ScopedLog()
{
    if (LogFile::ShouldLog(LogLevel::Trace))
        Log_Level(LogLevel::Trace, "Scope", "<- %s", func);
}
