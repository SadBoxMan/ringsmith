// Ringsmith launcher (ER-424): starting the game, judging how it ended, and the crash list
// (docs/launcher_design.md section 4.2). GPL-3.0, as the port.
#pragma once
#include "settings.h"

#include <cstdint>

namespace ringsmith
{
struct Folders // all beside the settings file
{
    explicit Folders(const std::filesystem::path &settingsFile);
    std::filesystem::path base, logs, crashes, cache;
    std::filesystem::path lastLog() const { return logs / "last_run.txt"; }
    std::filesystem::path previousLog() const { return logs / "previous_run.txt"; }
};

struct Ended
{
    bool started = false;
    std::uint32_t code = 0;     // the process's exit code, or Windows' error when it did not start
    std::uint32_t seconds = 0;
};

struct Verdict
{
    bool crashed = false;
    std::string reason;    // one or two short sentences for the player
    std::string lastError; // the game's own last error text, if any
};
Verdict judge(const Ended &e, std::string_view log);

// "" when the run used what was asked; else why the Hardware renderer gave way to Software.
std::string softwareFallback(std::string_view log);

// One game at a time: two would write the same memory cards. Held by the watcher for the whole run.
class RunLock
{
public:
    RunLock();
    ~RunLock();
    RunLock(const RunLock &) = delete;
    RunLock &operator=(const RunLock &) = delete;
    bool held() const { return m_handle != nullptr; }

private:
    void *m_handle = nullptr;
};
bool gameIsRunning();

// Starts the game for these settings and waits for its end. Its output goes to logs/last_run.txt.
Ended runGame(const Settings &s);

struct Crash
{
    std::filesystem::path file;
    std::string time, reason;
};
constexpr std::size_t kCrashesKept = 20;
// Writes the crash file and drops the oldest beyond kCrashesKept. Empty path: it could not be written.
std::filesystem::path recordCrash(const Settings &s, const Ended &e, const Verdict &v);
std::vector<Crash> listCrashes(const Folders &f); // newest first
bool deleteCrash(const Folders &f, const Crash &c);
} // namespace ringsmith
