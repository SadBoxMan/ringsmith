// ER-427: offline tests of the game's settings reader (er345_settings) and of the window's placing (er345_window_place.h),
// with the same sources as the build tree. No window, no GPU, no game. Writes only ringsmith.ini files in its own folder.
// Build and run: build_er345_tests.bat.
#include "er345_settings.h"
#include "er345_window_place.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

#include <windows.h>

namespace fs = std::filesystem;
using er345_settings::Plan;
using namespace er345_window;

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const std::string &what)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failed;
        std::printf("FAILED: %s\n", what.c_str());
    }
}
static void same(const std::string &got, const std::string &want, const std::string &what)
{
    check(got == want, what + ": got \"" + got + "\", wanted \"" + want + "\"");
}

static std::map<std::string, std::string> g_env;
static std::optional<std::string> fakeEnv(const char *name)
{
    const auto it = g_env.find(name);
    return it == g_env.end() ? std::nullopt : std::optional<std::string>(it->second);
}
static std::string sets(const Plan &p)
{
    std::string out;
    for (const auto &[a, b] : p.set)
        out += a + "=" + b + " ";
    return out;
}
static bool says(const Plan &p, const char *text)
{
    for (const std::string &l : p.lines)
        if (l.find(text) != std::string::npos)
            return true;
    return false;
}

static void planTests()
{
    g_env.clear();
    Plan p = er345_settings::plan("", fakeEnv);
    check(p.set.empty() && p.lines.empty() && p.gameFiles.empty(), "an empty file changes nothing and says nothing");

    // what the launcher writes into a new file (launcher_design.md 3, Q4), with the settings this game does not know yet
    const char *first = "; Ringsmith settings.\r\n[file]\r\nversion = 1\r\n\r\n[game]\r\nfiles = D:\\Games\\Eternal Ring\r\nprogram = ps2EntryRunner.exe\r\n\r\n"
                        "[window]\r\nmode = windowed\r\nsize = 1280x960\r\nmonitor = primary\r\nfps_title = on\r\n\r\n"
                        "[video]\r\nrenderer = hardware\r\naspect = 4:3\r\nfilter = crisp\r\nvsync = off\r\n\r\n"
                        "[sound]\r\nenabled = on\r\nvolume = 100\r\n\r\n[input]\r\npad_start_analog = on\r\n[keyboard]\r\nwalk.attack = X, Space\r\n\r\n"
                        "[advanced]\r\nhw_arith = hf\r\ngpu = auto\r\n";
    p = er345_settings::plan(first, fakeEnv);
    same(sets(p), "PS2X_WINDOW_MODE=windowed PS2X_WINDOW_SIZE=1280x960 PS2X_WINDOW_MONITOR=primary PS2X_FPS_TITLE=1 "
                  "PS2X_GS_RENDERER=hardware PS2X_ASPECT=4:3 PS2X_FILTER=crisp PS2X_VSYNC=0 PS2X_AUDIO=1 PS2X_GS_HW_ARITH=hf ", "the launcher's first file");
    same(p.gameFiles, "D:\\Games\\Eternal Ring", "the game's folder");
    same(p.ini.get("keyboard", "walk.attack").value_or("-"), "X, Space", "a key without a variable can be read");
    check(!says(p, "volume") && !says(p, "walk.attack") && !says(p, "pad_start"), "unknown keys are ignored without a word");
    check(!says(p, "not a value"), "and nothing is wrong with that file");

    g_env = {{"PS2X_WINDOW_MODE", "fullscreen"}, {"PS2X_AUDIO", ""}, {"PS2X_FPS_TITLE", "1"}};
    p = er345_settings::plan("[window]\nmode=borderless\nfps_title=on\n[sound]\nenabled=on\n", fakeEnv);
    same(sets(p), "PS2X_AUDIO=1 ", "a set variable is never replaced; an empty one is");
    check(says(p, "window.mode = borderless in the file; the variable PS2X_WINDOW_MODE = fullscreen wins"), "and the log says who wins");
    check(!says(p, "fps_title"), "no word when both say the same");
    g_env.clear();

    p = er345_settings::plan("[window]\nmode = big\nsize = 10x10\nmonitor = 2\n[video]\nrenderer = Software\n", fakeEnv);
    same(sets(p), "PS2X_GS_RENDERER=software ", "only good values are used, in their one form");
    check(says(p, "window.mode: \"big\" is not a value") && says(p, "window.size: \"10x10\"") && says(p, "window.monitor: \"2\""), "each bad value has its line");
    p = er345_settings::plan("[window]\nmonitor = -1920, -5\n[advanced]\ngpu = 1\n", fakeEnv);
    same(sets(p), "PS2X_WINDOW_MONITOR=-1920,-5 PS2X_GS_HW_DEVICE=1 ", "a monitor left of the main one; a card by number");
    p = er345_settings::plan("[file]\nversion = 7\n[window]\nmode = borderless\n", fakeEnv);
    check(sets(p) == "PS2X_WINDOW_MODE=borderless " && says(p, "newer program"), "a newer file: the known keys are read");
    p = er345_settings::plan("[file]\nversion = x\nhello\n", fakeEnv);
    check(says(p, "not a version") && says(p, "line 3 is not a setting"), "an odd version, an odd line");
    p = er345_settings::plan("[video]\naspect = Stretch\nfilter = SMOOTH\nvsync = yes\n", fakeEnv); // ER-428
    same(sets(p), "PS2X_ASPECT=stretch PS2X_FILTER=smooth PS2X_VSYNC=1 ", "the picture options");
    p = er345_settings::plan("[video]\naspect = 16:9\nfilter = big\nvsync = 2\n", fakeEnv);
    check(p.set.empty() && p.lines.size() == 3, "and three values they do not take");
    p = er345_settings::plan("[video]\nwide_view = 16:9\n", fakeEnv); // ER-445
    same(sets(p), "PS2X_WIDE=16:9 ", "the wide view");
    p = er345_settings::plan("[video]\nwide_view = 21:9\n", fakeEnv);
    check(p.set.empty() && p.lines.size() == 1, "and a shape it does not have yet");
    p = er345_settings::plan("[video]\nwide_view = 16:9\nwide_hud = Middle\n", fakeEnv); // ER-446
    same(sets(p), "PS2X_WIDE=16:9 PS2X_WIDE_HUD=middle ", "the HUD's place in the wide view");
    p = er345_settings::plan("[video]\nwide_hud = corners\n", fakeEnv);
    check(p.set.empty() && p.lines.size() == 1, "and a place it does not have");
    for (const std::string &bad : {std::string("[window]\nmode = borderless\n\0", 29), std::string("[window]\nmode = borderless\n\xFF"),
                                   "[window]\nmode = borderless\n" + std::string(ringsmith::kMaxSettingsBytes, ';')})
    {
        p = er345_settings::plan(bad, fakeEnv);
        check(p.set.empty() && p.gameFiles.empty() && says(p, "the defaults are used"), "not a settings file: nothing is taken, one line");
    }
    for (const ringsmith::Setting &s : er345_settings::settings())
    {
        check(*s.variable != 0, "every listed setting has a variable");
        same(ringsmith::normalized(s, s.builtIn).value_or("(no)"), s.builtIn, std::string("built-in default of ") + s.key);
        for (const char *never : {"PS2X_SPEEDUPS", "PS2X_XGKICK_PATH", "PS2X_VIF1_UNPACK", "PS2X_VU1_BULK", "PS2X_VU1_CAPTURE",
                                  "PS2X_VOLUME"})
            check(std::string_view(s.variable) != never, "read before main, or not in this program yet");
    }
}

static std::string var(const char *name)
{
    const char *v = std::getenv(name);
    return v ? v : "(unset)";
}
static void clearVars()
{
    for (const ringsmith::Setting &s : er345_settings::settings())
        _putenv_s(s.variable, "");
    _wputenv_s(L"PS2X_SETTINGS", L"");
}
static void put(const fs::path &p, const std::string &bytes)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}

static void loadTests()
{
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path here = fs::path(self).parent_path(), beside = here / "ringsmith.ini", other = here / L"er345 \u00E9" / "mine.ini";
    put(beside, "[game]\nfiles = game\n[window]\nmode = borderless\nsize = 800x600\n");
    put(other, "[game]\nfiles = C:\\Elsewhere\n[window]\nmode = fullscreen\n");

    clearVars();
    check(er345_settings::load(true).empty() && var("PS2X_WINDOW_MODE") == "(unset)" && er345_settings::file().text().empty(),
          "started with a path, as our scripts do: the file beside the program is not looked at");

    const fs::path boot = er345_settings::load(false);
    same(var("PS2X_WINDOW_MODE"), "borderless", "started without arguments: the file beside the program");
    check(boot == here / "game" / "SLUS_200.15", "and the game's folder from it, beside the file");
    same(er345_settings::fromVariable("window", "size").value_or("-"), "800x600", "read back through the variable");
    check(er345_settings::isGiven("window", "mode") && !er345_settings::isGiven("window", "monitor"), "what is given");

    clearVars();
    _wputenv_s(L"PS2X_SETTINGS", other.c_str());
    er345_settings::load(true);
    same(var("PS2X_WINDOW_MODE"), "fullscreen", "PS2X_SETTINGS names the file, in a folder with another letter");
    check(er345_settings::load(false) == fs::path("C:\\Elsewhere\\SLUS_200.15"), "and wins over the one beside the program");

    clearVars();
    _wputenv_s(L"PS2X_SETTINGS", other.c_str());
    _putenv_s("PS2X_WINDOW_MODE", "windowed");
    er345_settings::load(true);
    same(var("PS2X_WINDOW_MODE"), "windowed", "a variable beats the file");

    clearVars();
    _wputenv_s(L"PS2X_SETTINGS", (here / "not there.ini").c_str());
    check(er345_settings::load(false).empty() && var("PS2X_WINDOW_MODE") == "(unset)", "a file that is not there: nothing, and no other file instead");
    _wputenv_s(L"PS2X_SETTINGS", here.c_str());
    check(er345_settings::load(true).empty(), "a folder is not a file");

    clearVars();
    const HANDLE lock = CreateFileW(beside.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE && er345_settings::load(false).empty() && var("PS2X_WINDOW_MODE") == "(unset)", "a locked file: the defaults");
    CloseHandle(lock);

    clearVars();
    _putenv_s("PS2X_WINDOW_MODE", "big");
    check(er345_settings::isGiven("window", "mode") && !er345_settings::fromVariable("window", "mode"), "a bad variable is given, but has no value");
    clearVars();
    fs::remove(beside);
    fs::remove_all(other.parent_path());
    check(er345_settings::load(false).empty(), "no file, no arguments: no game");
}

static std::string text(const Rect &r)
{
    return std::to_string(r.x) + "," + std::to_string(r.y) + " " + std::to_string(r.w) + "x" + std::to_string(r.h);
}

static void placeTests()
{
    // LuciDin's desk: two monitors of 1920 x 1080, a 48 pixel taskbar, frames of 8, 31, 8, 8
    const std::vector<Screen> desk = {{{0, 0, 1920, 1080}, {0, 0, 1920, 1032}, true}, {{1920, 0, 1920, 1080}, {1920, 0, 1920, 1032}, false}};
    const Frame f{8, 31, 8, 8};
    check(primaryScreen(desk) == 0 && primaryScreen({desk[1], desk[0]}) == 1 && primaryScreen({}) == -1 && primaryScreen({desk[1]}) == 0, "the main monitor");
    check(screenWithCorner(desk, 1920, 0) == 1 && screenWithCorner(desk, 0, 0) == 0 && screenWithCorner(desk, 1921, 0) == -1, "a monitor by its corner");
    check(screenAt(desk, 2020, 100) == 1 && screenAt({desk[0]}, 2020, 100) == -1, "the place of today, and a desk without that monitor");
    check(screenAt(desk, 1919, 1079) == 0 && screenAt(desk, 1920, 1079) == 1 && screenAt(desk, 0, 1080) == -1 && screenAt(desk, -1, 0) == -1, "edges");
    same(text(centred(desk[0], 1280, 960, f)), "320,47 1280x960", "1280 x 960 fits a 1080 line desk");
    same(text(centred(desk[1], 640, 448, f)), "2560,303 640x448", "the second monitor");
    same(text(centred(desk[0], 1440, 1080, f)), "298,31 1324x993", "too high: smaller, the same shape");
    same(text(centred(desk[0], 4000, 500, f)), "8,408 1904x238", "too wide");
    same(text(centred({{0, 0, 320, 200}, {0, 0, 320, 200}, true}, 16384, 16384, f)), "79,31 161x161", "a very small monitor");
    for (int w = 320; w <= 4000; w += 37)
        for (int h = 224; h <= 3000; h += 41)
        {
            const Rect r = centred(desk[1], w, h, f);
            const bool inside = r.x - f.left >= 1920 && r.y - f.top >= 0 && r.x + r.w + f.right <= 3840 && r.y + r.h + f.bottom <= 1032;
            const bool kept = r.w > 0 && r.h > 0 && r.w <= w && r.h <= h && (w > 1904 || h > 993 || (r.w == w && r.h == h));
            if (!inside || !kept)
                check(false, "size " + std::to_string(w) + "x" + std::to_string(h) + " lands at " + text(r));
            ++g_checks;
        }
}

int main()
{
    planTests();
    loadTests();
    placeTests();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
