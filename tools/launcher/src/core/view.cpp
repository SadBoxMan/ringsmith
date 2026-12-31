// Ringsmith launcher (ER-425): see view.h.
#include "view.h"

#include <algorithm>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace fs = std::filesystem;

namespace ringsmith
{
namespace
{
struct Words
{
    const char *page, *section, *key, *label, *help;
    const char *needs; // the variable the game program must know
    bool advanced;
};
constexpr Words kWords[] = {
    {"Display", "video", "renderer", "Renderer", "Hardware uses the graphics card and is much faster. The picture is the same.", "PS2X_GS_RENDERER", false},
    {"Display", "window", "mode", "Window", "Alt+Enter switches while you play.", "PS2X_WINDOW_MODE", false},
    {"Display", "window", "size", "Window size", "", "PS2X_WINDOW_SIZE", false},
    {"Display", "window", "monitor", "Monitor", "", "PS2X_WINDOW_MONITOR", false},
    {"Display", "video", "wide_view", "Picture shape", "", "PS2X_WIDE", false}, // off = 4:3: settleShape()
    {"Display", "video", "wide_hud", "HUD position", "", "PS2X_WIDE_HUD", false}, // only with 16:9
    {"Display", "video", "filter", "Scaling", "How the picture is enlarged to the window.", "PS2X_FILTER", false},
    {"Display", "video", "vsync", "Vsync", "Stops tearing in Fullscreen. The game's speed stays the same.", "PS2X_VSYNC", false},
    {"Display", "window", "fps_title", "FPS in the title bar", "", "PS2X_FPS_TITLE", false},
    {"Display", "advanced", "hw_arith", "Hardware arithmetic", "Both give the same picture. Exact is very slow and only meant for checking.", "PS2X_GS_HW_ARITH", true},
    {"Display", "advanced", "gpu", "Graphics card", "", "PS2X_GS_HW_DEVICE", true},
    {"Sound", "sound", "enabled", "Sound", "", "PS2X_SPU2", false}, // ER-384: before it, "on" plays nothing
    {"Sound", "sound", "volume", "Volume", "", "PS2X_VOLUME", false},
    {"Controls", "input", "pad_start_analog", "Start in analog mode", "As if ANALOG had been pressed when the game starts.", "PS2X_PAD_START_ANALOG", false},
    {"Controls", "input", "pad_stick_as_dpad", "Left stick as D-pad", "In digital mode, the left stick also presses the D-pad.", "PS2X_PAD_STICK_AS_DPAD", false},
    {"Controls", "input", "pad_analog_triggers", "Analog triggers", "L2 and R2 follow how far you press. Only counts while the game reads pressure.", "PS2X_PAD_ANALOG_TRIGGERS", false},
};

struct ChoiceWords
{
    const char *key, *value, *label;
};
constexpr ChoiceWords kChoices[] = {
    {"renderer", "hardware", "Hardware (recommended)"}, {"renderer", "software", "Software"},
    {"mode", "windowed", "Windowed"}, {"mode", "borderless", "Borderless"}, {"mode", "fullscreen", "Fullscreen"},
    {"wide_view", "off", "4:3"}, {"wide_view", "16:9", "16:9"},
    {"wide_hud", "edges", "At the edges"}, {"wide_hud", "middle", "In the 4:3 middle"},
    {"filter", "crisp", "Crisp"}, {"filter", "smooth", "Smooth"}, {"filter", "sharp", "Sharp (uneven pixels)"},
    {"hw_arith", "hf", "Fast (recommended)"}, {"hw_arith", "sf", "Exact, very slow"},
};

std::string sizeLabel(const std::string &v)
{
    std::string out = v;
    if (const auto x = out.find('x'); x != std::string::npos)
        out.replace(x, 1, " x ");
    return out;
}
} // namespace

std::set<std::string> supportedVariables(const fs::path &program)
{
    std::set<std::string> out;
    const auto bytes = readFile(program, 512u * 1024u * 1024u);
    if (!bytes)
        return out;
    // whole names only: each is a C string in the program's data
    constexpr std::string_view mark = "PS2X_";
    for (auto at = bytes->find(mark); at != std::string::npos; at = bytes->find(mark, at + 1u))
    {
        std::size_t end = at;
        while (end < bytes->size() && end - at < 64u &&
               (((*bytes)[end] >= 'A' && (*bytes)[end] <= 'Z') || ((*bytes)[end] >= '0' && (*bytes)[end] <= '9') || (*bytes)[end] == '_'))
            ++end;
        if (at > 0u && (*bytes)[at - 1u] == '\0' && end < bytes->size() && (*bytes)[end] == '\0')
            out.insert(bytes->substr(at, end - at));
    }
    return out;
}

std::vector<std::string> gpuNames(std::string_view log)
{
    std::vector<std::string> out;
    constexpr std::string_view mark = "[er277] device ";
    for (auto at = log.find(mark); at != std::string_view::npos; at = log.find(mark, at + 1u))
    {
        const std::string_view line = log.substr(at + mark.size(), log.find_first_of("\r\n", at) - at - mark.size());
        const auto colon = line.find(": "), bracket = line.find(" (vendor ");
        if (colon != 1u || bracket == std::string_view::npos || line[0] != static_cast<char>('0' + out.size()) || out.size() >= 8u)
            break;
        out.emplace_back(line.substr(colon + 2u, bracket - colon - 2u));
    }
    return out;
}

std::vector<Page> settingPages(const Settings &s, const std::set<std::string> &supported,
                               const std::vector<MonitorInfo> &monitors, const std::vector<std::string> &gpus)
{
    std::vector<Page> pages;
    const bool wide = supported.contains("PS2X_WIDE") && s.value(*findSetting("video", "wide_view")) == "16:9";
    for (const Words &w : kWords)
    {
        if (!supported.contains(w.needs) || (std::string_view(w.key) == "wide_hud" && !wide))
            continue;
        Row r;
        r.setting = findSetting(w.section, w.key);
        r.label = w.label;
        r.help = w.help;
        r.advanced = w.advanced;
        const std::string_view key = w.key;
        const std::string now = s.value(*r.setting);
        if (r.setting->type == Type::Number)
        {
            const std::string_view c = r.setting->choices;
            r.low = std::stoi(std::string(c.substr(0, c.find('|'))));
            r.high = std::stoi(std::string(c.substr(c.find('|') + 1u)));
        }
        else if (key == "size")
        {
            int widest = 0, highest = 0;
            for (const MonitorInfo &m : monitors)
            {
                widest = std::max(widest, m.width);
                highest = std::max(highest, m.height);
            }
            // in the picture's shape; the size in use stays on the list when the shape changes
            using Sizes = std::vector<std::pair<int, int>>;
            const Sizes tv = {{640, 480}, {960, 720}, {1280, 960}, {1440, 1080}, {1920, 1440}, {2560, 1920}};
            const Sizes full = {{854, 480}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}};
            const auto text = [](const std::pair<int, int> &n) { return std::to_string(n.first) + "x" + std::to_string(n.second); };
            for (const auto &n : wide ? full : tv)
                if (monitors.empty() || (n.first < widest && n.second < highest))
                    r.options.push_back({text(n), ""});
            for (const auto &n : wide ? tv : full)
                if (text(n) == now)
                    r.options.push_back({now, ""});
            for (Option &o : r.options)
                o.label = sizeLabel(o.value);
        }
        else if (key == "monitor")
        {
            r.options.push_back({"primary", "Main monitor"});
            int n = 0;
            for (const MonitorInfo &m : monitors)
                r.options.push_back({std::to_string(m.x) + "," + std::to_string(m.y),
                                     std::to_string(++n) + ": " + std::to_string(m.width) + " x " + std::to_string(m.height) + (m.primary ? ", main" : "")});
        }
        else if (key == "gpu")
        {
            r.options.push_back({"auto", "Automatic (recommended)"});
            for (std::size_t i = 0; i < gpus.size(); ++i)
                r.options.push_back({std::to_string(i), gpus[i]});
        }
        else
            for (const ChoiceWords &c : kChoices)
                if (key == c.key)
                    r.options.push_back({c.value, c.label});
        // a good value that is not on the list (edited by hand, or a monitor that is away) stays choosable
        if (!r.options.empty() && std::none_of(r.options.begin(), r.options.end(), [&](const Option &o) { return o.value == now; }))
            r.options.push_back({now, key == "size"      ? sizeLabel(now) + " (custom)"
                                      : key == "monitor" ? "At " + now + " (not connected)"
                                                         : "Number " + now});
        if (pages.empty() || pages.back().name != w.page)
            pages.push_back({w.page, {}});
        pages.back().rows.push_back(std::move(r));
    }
    return pages;
}

void settleShape(Settings &s)
{
    const Setting &aspect = *findSetting("video", "aspect");
    if (s.value(aspect) != "4:3")
        s.set(aspect, "4:3");
}

void resetToFirstRun(Settings &s)
{
    for (const Setting &x : allSettings())
        if (std::string_view(x.section) != "game")
            s.set(x, x.firstRun);
}

std::vector<std::string> startNotices(const Settings &s, std::string_view lastLog)
{
    std::vector<std::string> out;
    if (s.state() == FileState::Unreadable)
        out.push_back("The settings file cannot be opened, so changes cannot be saved. Is it open in another program?");
    if (s.state() == FileState::Broken)
        out.push_back("The settings file was damaged. The old one is kept as ringsmith.broken.ini; please check your settings.");
    for (const Note &n : s.notes())
        if (!n.key.empty())
            out.push_back("Settings file, " + n.section + "." + n.key + ": " + n.text + ".");
    if (const std::string why = softwareFallback(lastLog); !why.empty())
        out.push_back("Last time the Hardware renderer could not start, so the game ran in Software: " + why);
    return out;
}

fs::path guessGameFolder(const fs::path &base)
{
    for (const fs::path &p : {base, base / "game"})
        if (const auto cnf = readFile(p / "SYSTEM.CNF", 4096u); cnf && sameText(bootFileOf(*cnf), kMainFile))
            return p;
    return {};
}

fs::path programPath(const Settings &s)
{
    const fs::path p = pathFromUtf8(s.value(*findSetting("game", "program")));
    return p.is_absolute() ? p : s.file().parent_path() / p;
}

Ready checkReady(const Settings &s, bool writeTest)
{
    return {checkGameFiles(pathFromUtf8(s.value(*findSetting("game", "files"))), Use::Extracted, writeTest),
            checkProgram(programPath(s))};
}

bool startWatcher(const fs::path &watcher, const fs::path &settingsFile, std::string *why)
{
    const auto fail = [&](std::string text) { if (why) *why = std::move(text); return false; };
    std::error_code ec;
    if (!fs::is_regular_file(watcher, ec))
        return fail("ringsmith_watch.exe is missing beside the launcher. Please unpack the launcher again.");
    if (gameIsRunning())
        return fail("The game is already running.");
    std::wstring cmd = L"\"" + watcher.wstring() + L"\" \"" + settingsFile.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(watcher.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, settingsFile.parent_path().c_str(), &si, &pi))
        return fail("Windows could not start the game's watcher (error " + std::to_string(GetLastError()) + ").");
    AllowSetForegroundWindow(ASFW_ANY); // so that the game's window, and a crash message, may come to the front
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
} // namespace ringsmith
