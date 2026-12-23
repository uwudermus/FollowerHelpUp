#include "game/Log.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>

// The test mod (testmod/) has a file of its own.
#ifndef FHU_LOG_FILE
#define FHU_LOG_FILE "FollowerHelpUp.log"
#endif

namespace fhu::log
{
namespace
{

// The file is written by this plugin itself, a line at a time, from whichever
// thread has something to say: the game's, the menu's, the engine's event
// threads.
std::mutex g_fileLock;
std::ofstream g_file;
std::atomic<Level> g_least{Level::Info};

[[nodiscard]] char LetterOf(Level level) noexcept
{
    switch (level)
    {
    case Level::Debug:
        return 'D';
    case Level::Info:
        return 'I';
    case Level::Warn:
        return 'W';
    case Level::Error:
        return 'E';
    }
    return '?';
}

} // namespace

void Init() noexcept
{
    try
    {
        const auto folder = SKSE::log::log_directory();
        if (!folder)
            return;
        const std::scoped_lock lock(g_fileLock);
        // A new file each time the game starts.
        g_file.open(*folder / FHU_LOG_FILE, std::ios::out | std::ios::trunc);
    }
    catch (...)
    {
        // No folder to write in, or a path that cannot be spelled: the mod
        // says nothing, and the game starts all the same.
    }
}

void SetLevel(Level level) noexcept
{
    g_least.store(level);
}

bool Enabled(Level level) noexcept
{
    return level >= g_least.load();
}

void Write(Level level, std::string_view text)
{
    if (!Enabled(level))
        return;

    // "[21:04:36.402] [I] ": the time of day on the player's own clock, so a
    // line can be set beside what they saw happen.
    const auto now = std::chrono::system_clock::now();
    const std::time_t second = std::chrono::system_clock::to_time_t(now);
    const auto sinceEpoch = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    std::tm local{};
    localtime_s(&local, &second);
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "[%02d:%02d:%02d.%03d] [%c] ", local.tm_hour, local.tm_min, local.tm_sec,
                  static_cast<int>(sinceEpoch.count() % 1000), LetterOf(level));

    const std::scoped_lock lock(g_fileLock);
    if (!g_file.is_open())
        return;
    // Out to the disk with every line: the last line before a crash is the
    // one that is wanted, and there are few enough of them.
    g_file << stamp << text << '\n';
    g_file.flush();
}

} // namespace fhu::log
