// Ringsmith launcher (ER-425): what the window shows, without any drawing: pages, rows, their words and choices.
// A restyled window uses the same list (docs/launcher_design.md section 4.4). GPL-3.0, as the port.
#pragma once
#include "gamefiles.h"
#include "run.h"

#include <set>

namespace ringsmith
{
struct MonitorInfo
{
    int x = 0, y = 0, width = 0, height = 0;
    bool primary = false;
};

struct Option
{
    std::string value, label;
};

struct Row
{
    const Setting *setting = nullptr;
    std::string label, help;
    std::vector<Option> options; // Switch: none; Number: none (a slider)
    int low = 0, high = 0;       // Number
    bool advanced = false;
};

struct Page
{
    std::string name;
    std::vector<Row> rows;
};

// The variables this game program knows: their names are in its file. A setting it does not know is not shown.
std::set<std::string> supportedVariables(const std::filesystem::path &program);

// Pages with settings, in order; a page without a row is left out.
std::vector<Page> settingPages(const Settings &s, const std::set<std::string> &supported,
                               const std::vector<MonitorInfo> &monitors, const std::vector<std::string> &gpuNames);

// Graphics cards by number, from the last run's log; empty before the first run.
std::vector<std::string> gpuNames(std::string_view log);

// The launcher knows two picture shapes (LuciDin, Thu 31 Dec 2026): 4:3 and 16:9, the wide view. Any other shape in
// the file (square, stretch, none) becomes 4:3, in memory; the next save writes it. PS2X_ASPECT still takes them all.
void settleShape(Settings &s);

void resetToFirstRun(Settings &s); // every setting but the game's place

// What to say at the top of the window, most important first.
std::vector<std::string> startNotices(const Settings &s, std::string_view lastLog);

// Where a new player's files may already be: beside the launcher, or in "game" there. Empty = nowhere.
std::filesystem::path guessGameFolder(const std::filesystem::path &base);
std::filesystem::path programPath(const Settings &s);

struct Ready
{
    std::vector<Finding> files, program;
    bool ok() const { return files.empty() && program.empty(); }
};
Ready checkReady(const Settings &s, bool writeTest);

// Starts ringsmith_watch.exe for this settings file and returns at once. False: why says what is wrong.
bool startWatcher(const std::filesystem::path &watcher, const std::filesystem::path &settingsFile, std::string *why);
} // namespace ringsmith
