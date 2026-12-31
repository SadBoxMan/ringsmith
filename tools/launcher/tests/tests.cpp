// ER-424: offline tests of the launcher's core. No window, no GPU, no game. Everything is written below a fresh folder
// in the build folder. Options:
//   --check-folder <folder>   only looks at a real game folder (reads, never writes) and prints what it finds
//   --supported <program>     the settings a game program knows, as the window will show them
//   --extract <iso or drive> <folder>
//   --judge <log> <code>      prints the verdict on a real log
#include "../src/core/extract.h"
#include "../src/core/gamefiles.h"
#include "../src/core/run.h"
#include "../src/core/theme.h"
#include "../src/core/view.h"

#include <windows.h>
#include <winioctl.h>

#include <cstdio>
#include <fstream>

using namespace ringsmith;
namespace fs = std::filesystem;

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

static fs::path g_root;
static fs::path fresh(const char *name)
{
    const fs::path p = g_root / name;
    fs::create_directories(p);
    return p;
}
static void put(const fs::path &p, const std::string &bytes)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
static std::string take(const fs::path &p) { return readFile(p, 1u << 30).value_or("(none)"); }
static const Setting &S(const char *section, const char *key)
{
    const Setting *s = findSetting(section, key);
    if (!s)
    {
        std::printf("no such setting %s.%s\n", section, key);
        std::exit(3);
    }
    return *s;
}
static const Environment kNoEnv = [](const char *) { return std::optional<std::string>(); };
static std::string listed(const std::vector<std::pair<std::string, std::string>> &v)
{
    std::string out;
    for (const auto &[a, b] : v)
        out += a + "=" + b + " ";
    return out;
}

static void iniTests()
{
    Ini i;
    const std::string text = "; hello\r\n[Window]\r\n  Mode = borderless  \r\n\r\n; note\r\n[keyboard]\r\nwalk.attack = X, Space\r\nnonsense\r\n\r\n[new]\r\nkey = a ; b = c\r\n";
    check(i.parse(text), "a plain file parses");
    same(i.text(), text, "unchanged text is written back byte for byte");
    same(i.get("window", "MODE").value_or("-"), "borderless", "names ignore case, values are trimmed");
    same(i.get("keyboard", "walk.attack").value_or("-"), "X, Space", "a dotted key and a list");
    same(i.get("new", "key").value_or("-"), "a ; b = c", "';' and '=' inside a value");
    check(i.oddLines().size() == 1u && i.oddLines()[0] == 8, "the odd line is named");
    check(!i.get("window", "size"), "a missing key is nothing");
    i.set("window", "mode", "windowed");
    i.set("window", "size", "1x1");
    i.set("video", "vsync", "on\n[evil]");
    same(i.text(), "; hello\r\n[Window]\r\nmode = windowed\r\nsize = 1x1\r\n\r\n; note\r\n[keyboard]\r\nwalk.attack = X, Space\r\nnonsense\r\n\r\n[new]\r\nkey = a ; b = c\r\n\r\n[video]\r\nvsync = on [evil]\r\n",
         "changes land in place, the rest stays");
    check(i.parse("[a]\nk = 1\nk = 2\n") && i.get("a", "k") == "2", "a key given twice: the last counts");
    i.set("a", "k", "3");
    check(i.get("a", "k") == "3", "and the last is the one changed");
    check(i.parse("") && i.text().empty(), "an empty file is a good file");
    check(i.parse("[a]\nk = 1") && i.get("a", "k") == "1", "no line break at the end");
    check(i.parse("[a]\nk =\n") && i.get("a", "k") == "", "an empty value is given, not missing");
    check(i.parse("\xEF\xBB\xBF[a]\nk = \xC3\xA9\n") && i.get("a", "k") == "\xC3\xA9", "Notepad's byte-order mark, and UTF-8");
    same(i.text().substr(0, 4), "\xEF\xBB\xBF[", "the mark is kept");
    check(!i.parse(std::string("[a]\0k", 5)), "NUL: not text");
    for (const char *bad : {"\xFF", "\xC3", "\xC0\x80", "\xE2\x82", "\xED\xA0\x80", "\xF4\x90\x80\x80", "a\x80", "\xC3(", "\xE2\x82("})
        check(!i.parse(bad), "broken UTF-8 is refused");
    for (const char *good : {"\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "x\xE2\x82\xAC"})
        check(i.parse(good), "good UTF-8 at the very end is taken");
    check(!i.parse(std::string(kMaxSettingsBytes + 1u, 'a')), "too large");
    check(i.parse(std::string(kMaxSettingsBytes, 'a')), "just small enough");
}

static void valueTests()
{
    struct { const char *section, *key, *in, *want; } rows[] = {
        {"window", "mode", "BorderLess", "borderless"}, {"window", "mode", "big", nullptr}, {"window", "mode", "", nullptr},
        {"window", "size", "1280 X 960", "1280x960"}, {"window", "size", "1280", nullptr}, {"window", "size", "10x10", nullptr},
        {"window", "size", "99999x960", nullptr}, {"window", "size", "1280x960x2", nullptr}, {"window", "size", "99999999999x960", nullptr},
        {"window", "monitor", "Primary", "primary"}, {"window", "monitor", "1920, 0", "1920,0"}, {"window", "monitor", "-1920,-5", "-1920,-5"},
        {"window", "monitor", "2", nullptr}, {"window", "fps_title", "Yes", "on"}, {"window", "fps_title", "0", "off"},
        {"window", "fps_title", "maybe", nullptr}, {"video", "aspect", "4:3", "4:3"}, {"sound", "volume", "100", "100"},
        {"sound", "volume", "101", nullptr}, {"sound", "volume", "-1", nullptr}, {"sound", "volume", "5%", nullptr},
        {"advanced", "gpu", "auto", "auto"}, {"advanced", "gpu", "8", nullptr}, {"game", "files", "  ", nullptr},
        {"game", "files", "D:\\A B", "D:\\A B"}};
    for (const auto &r : rows)
        same(normalized(S(r.section, r.key), r.in).value_or("(no)"), r.want ? r.want : "(no)", std::string(r.key) + " = " + r.in);
    for (const Setting &s : allSettings())
    {
        if (s.type != Type::Text)
        {
            same(normalized(s, s.builtIn).value_or("(no)"), s.builtIn, std::string("built-in default of ") + s.key);
            same(normalized(s, s.firstRun).value_or("(no)"), s.firstRun, std::string("first-run value of ") + s.key);
        }
        for (const char *early : {"PS2X_SPEEDUPS", "PS2X_XGKICK_PATH", "PS2X_VIF1_UNPACK", "PS2X_VU1_BULK", "PS2X_VU1_CAPTURE"})
            check(std::string_view(s.variable) != early, "a variable the game reads before main is not a setting");
    }
}

static void fileTests()
{
    const fs::path dir = fresh("settings");
    const fs::path file = dir / "ringsmith.ini";
    Settings s;
    std::string why;

    // no file: built-in defaults, nothing for the game
    check(s.load(file) == FileState::Missing && s.notes().empty(), "no file");
    same(s.value(S("window", "size")), "640x448", "no file: today's window");
    same(listed(s.variables(kNoEnv)), "", "no file: no variable set");
    s.startNew();
    check(s.save(&why), "a new file is saved: " + why);
    check(s.load(file) == FileState::Good && s.notes().empty(), "the new file reads back clean");
    for (const Setting &x : allSettings())
        if (*x.firstRun)
            same(s.value(x), x.firstRun, std::string("new file: ") + x.key);
    same(listed(s.variables(kNoEnv)),
         "PS2X_WINDOW_MODE=windowed PS2X_WINDOW_SIZE=1280x960 PS2X_WINDOW_MONITOR=primary PS2X_FPS_TITLE=1 PS2X_GS_RENDERER=hardware "
         "PS2X_ASPECT=4:3 PS2X_WIDE=off PS2X_WIDE_HUD=edges PS2X_FILTER=crisp PS2X_VSYNC=0 PS2X_AUDIO=1 PS2X_VOLUME=100 PS2X_PAD_START_ANALOG=0 "
         "PS2X_PAD_ANALOG_TRIGGERS=0 PS2X_PAD_STICK_AS_DPAD=0 PS2X_GS_HW_ARITH=hf ",
         "new file: the variables");
    check(!fs::exists(dir / "ringsmith.ini.tmp"), "no temporary file is left");

    // a missing key, an unknown value, unknown keys
    put(file, "[file]\nversion = 1\n[window]\nmode = big\n[future]\nthing = 7\n[video]\nrenderer = SOFTWARE\n");
    check(s.load(file) == FileState::Good, "odd values: still a good file");
    check(s.notes().size() == 1u && s.notes()[0].key == "mode", "one note, for the bad value only");
    same(s.value(S("window", "mode")), "windowed", "bad value: that key's default");
    same(listed(s.variables(kNoEnv)), "PS2X_GS_RENDERER=software ", "only the good value reaches the game");
    check(s.set(S("video", "vsync"), "on") && !s.set(S("video", "vsync"), "perhaps"), "set takes good values only");
    check(s.save(), "saved");
    same(take(file), "[file]\nversion = 1\n[window]\nmode = big\n[future]\nthing = 7\n[video]\nrenderer = SOFTWARE\nvsync = on\n",
         "saving keeps the bad value and the unknown section");

    // a variable wins
    const Environment env = [](const char *n) -> std::optional<std::string>
    {
        if (std::string_view(n) == "PS2X_GS_RENDERER") return "hardware";
        if (std::string_view(n) == "PS2X_VSYNC") return ""; // set but empty = not set
        return std::nullopt;
    };
    same(s.overriddenBy(S("video", "renderer"), env).value_or("-"), "hardware", "the variable that wins is named");
    same(listed(s.variables(env)), "PS2X_VSYNC=1 ", "a set variable is never replaced; an empty one is");

    // versions
    put(file, "[file]\nversion = 9\n[video]\nvsync = on\nnew_thing = 3\n");
    check(s.load(file) == FileState::Good && s.fileVersion() == 9 && s.notes().size() == 1u, "a newer version is read, with a note");
    same(s.value(S("video", "vsync")), "on", "newer version: known keys count");
    const std::string newer = take(file);
    s.set(S("video", "vsync"), "off");
    check(s.save(), "newer version saved");
    same(take(dir / "ringsmith.v9.ini"), newer, "a copy of the newer file is kept");
    same(take(file), "[file]\nversion = 9\n[video]\nvsync = off\nnew_thing = 3\n", "its version and new keys stay");
    s.set(S("video", "vsync"), "on");
    check(s.save() && take(dir / "ringsmith.v9.ini") == newer, "the first copy is not overwritten");
    put(file, "[file]\nversion = soon\n");
    check(s.load(file) == FileState::Good && s.fileVersion() == 1 && s.notes().size() == 1u, "a version that is no number");

    // broken
    const std::string junk("\x7F" "ELF\0\1\2", 7);
    put(file, junk);
    check(s.load(file) == FileState::Broken && s.notes().size() == 1u, "a file that is no text is broken");
    same(take(file), junk, "loading changes nothing");
    same(s.value(S("video", "renderer")), "hardware", "broken: defaults");
    s.startNew();
    check(s.save(), "a new file after a broken one");
    same(take(dir / "ringsmith.broken.ini"), junk, "the broken one is kept aside");
    put(file, junk);
    s.load(file);
    s.startNew();
    check(s.save() && fs::exists(dir / "ringsmith.broken-2.ini"), "a second broken one does not replace the first");

    // unreadable: held open by someone who shares nothing
    put(file, "[video]\nvsync = on\n");
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    check(s.load(file) == FileState::Unreadable, "a locked file is unreadable, not missing");
    s.startNew();
    check(!s.save(&why), "and is not overwritten");
    CloseHandle(h);
    same(take(file), "[video]\nvsync = on\n", "its text is whole");

    // the file is write-protected, the folder is not there
    s.load(file);
    s.set(S("video", "vsync"), "off");
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
    why.clear();
    check(!s.save(&why) && !why.empty(), "a write-protected file: saving fails with a reason");
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
    same(take(file), "[video]\nvsync = on\n", "and the old file is whole");
    check(!fs::exists(dir / "ringsmith.ini.tmp"), "and no temporary file is left");
    s.load(dir / "nowhere" / "ringsmith.ini");
    s.startNew();
    check(!s.save(&why), "no folder: saving fails");

    const fs::path odd = fresh("settings") / pathFromUtf8("\xC3\xA9\xE7\x92\xB0") / "ringsmith.ini";
    fs::create_directories(odd.parent_path());
    s.load(odd);
    s.startNew();
    check(s.set(S("game", "files"), utf8(odd.parent_path())) && s.save() && s.load(odd) == FileState::Good, "a folder with other letters");
    check(pathFromUtf8(s.value(S("game", "files"))) == odd.parent_path(), "and such a path as a value");
}

static void makeSized(const fs::path &p, std::uint64_t size)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).put('x');
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD got = 0;
    DeviceIoControl(h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &got, nullptr); // takes no disk space
    LARGE_INTEGER at;
    at.QuadPart = static_cast<LONGLONG>(size);
    SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
    SetEndOfFile(h);
    CloseHandle(h);
}

static bool has(const std::vector<Finding> &f, Problem p, const char *file = nullptr)
{
    for (const Finding &x : f)
        if (x.problem == p && !x.message.empty() && (!file || x.file == file))
            return true;
    return false;
}

static void gameFileTests()
{
    same(sha1Hex(""), "da39a3ee5e6b4b0d3255bfef95601890afd80709", "SHA-1 of nothing");
    same(sha1Hex("abc"), "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1 of abc");
    same(sha1Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"), "84983e441c3bd26ebaae4aa1f95129e5e54670f1", "SHA-1, two blocks");
    same(sha1Hex(std::string(1000000, 'a')), "34aa973cd4c4daa4f61eeb2bdbad27316534016f", "SHA-1 of a million a");
    same(bootFileOf("BOOT2 = cdrom0:\\SLUS_200.15;1\r\nVER = 1.00\r\n"), "SLUS_200.15", "the US disc's line");
    same(bootFileOf("VER = 1.00\nboot2=cdrom0:SLES_123.45"), "SLES_123.45", "other spellings");
    same(bootFileOf("BOOT = cdrom:\\SLUS_000.01;1\n"), "", "a PlayStation 1 disc");

    const fs::path dir = fresh("game");
    const std::string cnf = "BOOT2 = cdrom0:\\SLUS_200.15;1\r\nVER = 1.00\r\n";
    check(has(checkGameFiles("", Use::Extracted, true), Problem::NoFolder), "no folder given");
    check(has(checkGameFiles(dir / "nope", Use::Extracted, true), Problem::NoFolder), "a folder that is not there");
    check(has(checkGameFiles(dir, Use::Extracted, true), Problem::NotAGame), "an empty folder");
    put(dir / "SYSTEM.CNF", "BOOT2 = cdrom0:\\SLES_500.51;1\r\n");
    const auto other = checkGameFiles(dir, Use::Extracted, true);
    check(other.size() == 1u && has(other, Problem::OtherGame), "another game: one clear message");

    put(dir / "SYSTEM.CNF", cnf);
    auto f = checkGameFiles(dir, Use::Extracted, true);
    check(f.size() == discFiles().size() - 1u, "every other file is named as missing");
    for (const DiscFile &d : discFiles())
        if (std::string_view(d.path) != "SYSTEM.CNF")
            makeSized(dir / d.path, d.size);
    f = checkGameFiles(dir, Use::Extracted, true);
    check(f.size() == 1u && has(f, Problem::WrongContent, "SLUS_200.15"), "right sizes, wrong main file");
    makeSized(dir / "ERDATA.BIN", 1000u);
    fs::remove(dir / "IOP/LIBSD.IRX");
    makeSized(dir / "STAFF.PSS", 85770245u);
    f = checkGameFiles(dir, Use::Extracted, true);
    check(f.size() == 4u && has(f, Problem::WrongSize, "ERDATA.BIN") && has(f, Problem::WrongSize, "STAFF.PSS") &&
              has(f, Problem::Missing, "IOP/LIBSD.IRX"), "cut short, too long and missing, all in one go");
    bool probe = false;
    for (const auto &e : fs::directory_iterator(dir))
        probe = probe || utf8(e.path().filename()).find("write_test") != std::string::npos;
    check(!probe, "the write test leaves nothing behind");

    const fs::path odd = fresh("game_odd") / pathFromUtf8("\xC3\xA9");
    put(odd / "SYSTEM.CNF", cnf);
    check(has(checkGameFiles(odd, Use::Extracted, true), Problem::PathLetters), "letters the game cannot take yet");
    const fs::path windows = "C:\\Windows\\System32"; // not writable without administrator rights
    std::string why;
    if (writeFileSwapped(windows / "ringsmith_write_test.tmp", "x", &why))
        fs::remove(windows / "ringsmith_write_test.tmp"); // run as administrator: nothing to learn
    else
        check(!why.empty(), "a folder that cannot be written gives a reason");
    check(has(checkProgram(dir / "ps2EntryRunner.exe"), Problem::NoProgram), "no program");
    check(checkProgram(dir / "SYSTEM.CNF").empty(), "a program that is there");
    fs::remove_all(dir);
}

static void judgeTests()
{
    const Ended ok{true, 0u, 10u};
    check(!judge(ok, "").crashed, "code 0 and a silent log is a normal end");
    check(!judge(ok, "[run] window close requested, breakingGame thread returned.").crashed, "closed by the player");
    check(!judge(ok, "[run] window close requestedError during program execution: x").crashed, "an error after the close does not count");
    check(judge(ok, "xxError during program execution: boom\nmore").lastError == "Error during program execution: boom", "the game's own error, mid-line");
    check(judge({true, 0xC0000005u, 1u}, "[run] window close requested").crashed, "a crash while closing still counts");
    check(judge({false, 2u, 0u}, "").crashed, "a program that did not start");
    same(softwareFallback("a\n[er277] renderer: hardware (default), tile raster arithmetic hf\n"), "", "hardware: no fallback");
    same(softwareFallback("[er277] renderer: software (PS2X_GS_RENDERER=software)\n"), "", "software as asked: no fallback");
    same(softwareFallback("[er277] renderer: software (default; the Hardware renderer did not start: no Vulkan 1.3 device)\nx"),
         "no Vulkan 1.3 device", "the fallback's reason");
}

struct Watched
{
    DWORD code = 99;
    std::string log;
    std::vector<Crash> crashes;
};
static Watched watch(const fs::path &dir, const char *what, const fs::path &build)
{
    SetEnvironmentVariableA("FAKE_GAME", what);
    std::wstring cmd = L"\"" + (build / "ringsmith_watch.exe").wstring() + L"\" \"" + (dir / "ringsmith.ini").wstring() + L"\" --quiet";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    Watched w;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return w;
    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &w.code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    const Folders f(dir / "ringsmith.ini");
    w.log = take(f.lastLog());
    w.crashes = listCrashes(f);
    return w;
}

static void watchTests(const fs::path &build)
{
    const fs::path dir = fresh("run with space");
    fs::create_directories(dir / "my game");
    Settings s;
    s.load(dir / "ringsmith.ini");
    s.startNew();
    s.set(S("game", "files"), utf8(dir / "my game"));
    s.set(S("game", "program"), utf8(build / "fake_game.exe"));
    s.set(S("video", "renderer"), "software");
    check(s.save(), "settings for the run tests");
    SetEnvironmentVariableA("PS2X_VSYNC", "1"); // the player's own variable

    Watched w = watch(dir, "close", build);
    check(w.code == 0 && w.crashes.empty(), "a normal end: no crash, code 0");
    const auto line = [&](const std::string &l) { check(w.log.find(l + "\r\n") != std::string::npos, "the game got: " + l); };
    line("arg " + utf8(dir / "my game" / "SLUS_200.15"));
    line("cwd " + utf8(dir / "my game"));
    line("env PS2X_GS_RENDERER=software");
    line("env PS2X_FPS_TITLE=1");
    line("env PS2X_VSYNC=1"); // the file says off: the variable wins
    line("env PS2X_GS_HW_DEVICE=(unset)");
    line("env PS2X_SETTINGS=" + utf8(dir / "ringsmith.ini"));
    line("env PS2X_GS_HW_PIPECACHE=" + utf8(dir / "cache" / "shaders.bin"));
    line("console no");
    SetEnvironmentVariableA("PS2X_VSYNC", nullptr);
    check(watch(dir, "close_then_error", build).crashes.empty(), "an error while closing: no crash");
    check(fs::exists(dir / "logs" / "previous_run.txt"), "the log before is kept");

    struct { const char *what, *reason, *last; } rows[] = {
        {"game_error", "The game stopped on an error.", "Error during program execution: EE invocation stack space exhausted"},
        {"returned", "The game stopped by itself, without an error message.", "none"},
        {"fatal", "The game stopped on an error.", "[main] fatal exception: no disc"},
        {"killed", "The game ended with an error, or was ended from outside (for example by the Task Manager).", "none"},
        {"access", "The game used memory it must not use (an access violation).", "none"},
        {"stack", "The game ran out of stack space.", "none"},
        {"abort", "The game stopped itself after finding an internal error.", "none"},
        {"throw", "The game stopped on an error it did not handle.", "none"},
        {"odd", "The game ended with the unknown code 0x0000004D.", "none"},
    };
    std::size_t n = 0;
    for (const auto &r : rows)
    {
        w = watch(dir, r.what, build);
        check(w.code == 1 && w.crashes.size() == ++n, std::string(r.what) + ": one crash file more");
        if (w.crashes.empty())
            continue;
        same(w.crashes[0].reason, r.reason, r.what);
        check(w.crashes[0].time.size() == 19u, "its time");
        const std::string text = take(w.crashes[0].file);
        check(text.find(std::string("Last error: ") + r.last) != std::string::npos, std::string(r.what) + ": the last error");
        check(text.find("video.renderer = software\n") != std::string::npos && text.find("cwd ") != std::string::npos, "settings and log inside");
    }
    w = watch(dir, "long_log", build);
    const auto size = w.crashes.empty() ? 0u : fs::file_size(w.crashes[0].file);
    check(size > 2000000u && size < 2200000u, "a long log is cut to about 2 MB: " + std::to_string(size));
    for (int i = 0; i < 12; ++i)
        w = watch(dir, "odd", build);
    check(w.crashes.size() == kCrashesKept, "only the newest are kept: " + std::to_string(w.crashes.size()));
    const Folders f(dir / "ringsmith.ini");
    check(deleteCrash(f, w.crashes[0]) && listCrashes(f).size() == kCrashesKept - 1u, "one is deleted");
    Crash outside;
    outside.file = dir / "ringsmith.ini";
    check(!deleteCrash(f, outside) && fs::exists(outside.file), "a file outside the list is never deleted");

    s.set(S("game", "program"), "nothing.exe");
    s.save();
    w = watch(dir, "close", build);
    check(w.code == 1 && !w.crashes.empty() && w.crashes[0].reason == "Windows could not start the game program (error 2).", "no program: said so");
    SetEnvironmentVariableA("FAKE_GAME", nullptr);
}

static const Row *row(const std::vector<Page> &pages, const char *page, const char *key)
{
    for (const Page &p : pages)
        if (p.name == page)
            for (const Row &r : p.rows)
                if (std::string_view(r.setting->key) == key)
                    return &r;
    return nullptr;
}
static std::string options(const Row *r)
{
    std::string out;
    if (r)
        for (const Option &o : r->options)
            out += o.value + "=" + o.label + "|";
    return out;
}

static void viewTests(const fs::path &build)
{
    const fs::path dir = fresh("view");
    put(dir / "game.exe", std::string("xx\0PS2X_GS_RENDERER\0PS2X_VOLUMES\0..PS2X_VSYNC\0\0PS2X_FPS_TITLE\0PS2X_ASPECT", 73));
    const auto found = supportedVariables(dir / "game.exe");
    check(found == std::set<std::string>{"PS2X_GS_RENDERER", "PS2X_VOLUMES", "PS2X_FPS_TITLE"}, "whole variable names only");
    check(supportedVariables(dir / "none.exe").empty(), "no program, no settings");

    std::set<std::string> all;
    for (const Setting &x : allSettings())
        all.insert(x.variable);
    all.insert("PS2X_SPU2");
    Settings s;
    s.load(dir / "ringsmith.ini");
    s.startNew();
    const std::vector<MonitorInfo> two = {{0, 0, 1920, 1080, true}, {1920, 0, 1920, 1080, false}};
    auto pages = settingPages(s, all, two, {"Card A"});
    std::size_t rows = 0;
    for (const Page &p : pages)
        for (const Row &r : p.rows)
        {
            ++rows;
            check(!r.label.empty(), "every row has words");
            if (r.setting->type == Type::Choice || r.setting->type == Type::Size || r.setting->type == Type::Monitor)
            {
                check(r.options.size() >= 2u, std::string(r.setting->key) + " has choices");
                bool now = false;
                for (const Option &o : r.options)
                {
                    check(!o.label.empty() && normalized(*r.setting, o.value) == o.value, "each choice can be saved: " + o.value);
                    now = now || o.value == s.value(*r.setting);
                }
                check(now, std::string(r.setting->key) + ": the value in use is on the list");
            }
        }
    check(rows == allSettings().size() - 4u, "shown when the game knows it: all but the game's place, aspect (part of the shape) and, at 4:3, the HUD's place");
    same(options(row(pages, "Display", "wide_view")), "off=4:3|16:9=16:9|", "the picture shape: 4:3 and 16:9, nothing else");
    check(!row(pages, "Display", "aspect") && !row(pages, "Display", "wide_hud"), "no HUD place at 4:3");
    s.set(S("video", "wide_view"), "16:9");
    pages = settingPages(s, all, two, {});
    same(options(row(pages, "Display", "wide_hud")), "edges=At the edges|middle=In the 4:3 middle|", "the HUD's place with 16:9");
    same(options(row(pages, "Display", "size")), "854x480=854 x 480|1280x720=1280 x 720|1600x900=1600 x 900|1280x960=1280 x 960|", "16:9 window sizes, and the one in use");
    check(listed(s.variables(kNoEnv)).find("PS2X_ASPECT=4:3 PS2X_WIDE=16:9 PS2X_WIDE_HUD=edges ") != std::string::npos, "what the game gets for 16:9");
    s.set(S("video", "wide_view"), "off");
    pages = settingPages(s, all, two, {"Card A"});
    // shapes the launcher no longer offers, and files from before ER-448
    for (const char *old : {"[video]\naspect = square\n", "[video]\naspect = stretch\n", "[video]\naspect = 4:3\n", "[video]\nvsync = on\n", ""})
    {
        put(dir / "old.ini", old);
        Settings o;
        check(o.load(dir / "old.ini") == FileState::Good && startNotices(o, "").empty(), "an older file opens without a word");
        settleShape(o);
        same(o.value(S("video", "aspect")) + " " + o.value(S("video", "wide_view")), "4:3 off", "and is 4:3");
        same(take(dir / "old.ini"), old, "opening writes nothing");
        check(o.save() && o.load(dir / "old.ini") == FileState::Good && o.value(S("video", "aspect")) == "4:3", "the next save does");
    }
    put(dir / "old.ini", "[video]\naspect = square\nwide_view = 16:9\nwide_hud = middle\n");
    Settings o;
    o.load(dir / "old.ini");
    settleShape(o);
    same(listed(o.variables(kNoEnv)), "PS2X_ASPECT=4:3 PS2X_WIDE=16:9 PS2X_WIDE_HUD=middle ", "a file with the wide view keeps it");
    const Environment square = [](const char *n) { return std::string_view(n) == "PS2X_ASPECT" ? std::optional<std::string>("square") : std::nullopt; };
    same(listed(o.variables(square)), "PS2X_WIDE=16:9 PS2X_WIDE_HUD=middle ", "PS2X_ASPECT=square still wins as a variable");
    const std::set<std::string> before = {"PS2X_GS_RENDERER", "PS2X_ASPECT"};
    check(settingPages(o, before, two, {})[0].rows.size() == 1u, "a game without the wide view: no shape to choose");
    check(pages.size() == 3u && pages[0].name == "Display" && pages[2].name == "Controls", "the pages");
    same(options(row(pages, "Display", "monitor")), "primary=Main monitor|0,0=1: 1920 x 1080, main|1920,0=2: 1920 x 1080|", "the monitors");
    same(options(row(pages, "Display", "size")), "640x480=640 x 480|960x720=960 x 720|1280x960=1280 x 960|", "window sizes that fit");
    same(options(row(pages, "Display", "gpu")), "auto=Automatic (recommended)|0=Card A|", "the graphics cards");
    s.set(S("window", "size"), "1000x700");
    s.set(S("window", "monitor"), "-1920,0");
    s.set(S("advanced", "gpu"), "3");
    pages = settingPages(s, all, two, {});
    check(options(row(pages, "Display", "size")).find("1000x700=1000 x 700 (custom)|") != std::string::npos, "a size set by hand");
    check(options(row(pages, "Display", "monitor")).find("-1920,0=At -1920,0 (not connected)|") != std::string::npos, "a monitor that is away");
    check(options(row(pages, "Display", "gpu")).find("3=Number 3|") != std::string::npos, "a card not seen yet");
    const std::set<std::string> today = {"PS2X_GS_RENDERER", "PS2X_FPS_TITLE", "PS2X_AUDIO"};
    pages = settingPages(s, today, two, {});
    check(pages.size() == 1u && pages[0].rows.size() == 2u, "today's program: no sound page, no window modes");
    s.set(S("game", "files"), "D:\\x");
    resetToFirstRun(s);
    check(s.value(S("window", "size")) == "1280x960" && s.value(S("game", "files")) == "D:\\x", "a reset keeps the game's place");

    const auto names = gpuNames("a\n[er277] device 0: NVIDIA GeForce RTX 3050 (vendor 0x10de, device 0x2582)\r\n[er277] device 1: B (x) (vendor 0x1, y)\n[er277] using device 0: NVIDIA, z\n");
    check(names == std::vector<std::string>{"NVIDIA GeForce RTX 3050", "B (x)"}, "graphics cards from the log");
    check(gpuNames("[er277] device 0: cut").empty(), "a log that was cut");

    put(dir / "ringsmith.ini", "[window]\nmode = big\n");
    s.load(dir / "ringsmith.ini");
    auto notes = startNotices(s, "[er277] renderer: software (default; the Hardware renderer did not start: no device)");
    check(notes.size() == 2u && notes[0].find("window.mode") != std::string::npos && notes[1].find("no device") != std::string::npos, "the notices");
    check(startNotices(Settings{}, "").empty(), "nothing to say, nothing said");

    check(guessGameFolder(dir).empty(), "no game beside the launcher");
    put(dir / "game" / "SYSTEM.CNF", "BOOT2 = cdrom0:\\SLUS_200.15;1\r\n");
    check(guessGameFolder(dir) == dir / "game", "a game folder beside the launcher is found");
    s.set(S("game", "program"), "game.exe");
    check(programPath(s) == dir / "game.exe", "a program name without a folder is beside the launcher");
    const Ready r = checkReady(s, false);
    check(!r.ok() && r.program.empty() && has(r.files, Problem::NoFolder), "what is still missing");

    std::string why;
    check(!startWatcher(dir / "ringsmith_watch.exe", dir / "ringsmith.ini", &why) && why.find("missing") != std::string::npos, "no watcher: said so");
    check(!gameIsRunning(), "no game runs");
    {
        const RunLock one;
        const RunLock second;
        check(one.held() && !second.held() && gameIsRunning(), "one game at a time");
        check(!startWatcher(build / "ringsmith_watch.exe", dir / "ringsmith.ini", &why) && why == "The game is already running.", "the launcher does not start a second");
        check(watch(dir, "close", build).code == 3u, "nor does the watcher");
    }
    check(!gameIsRunning(), "and free again");
}

static void themeTests(const fs::path &shipped)
{
    const fs::path dir = fresh("theme");
    const Theme plain = loadTheme(dir / "none");
    check(plain.notes.empty() && plain.title == "ETERNAL RING", "no theme folder: the plain look");
    if (!shipped.empty())
    {
        const Theme t = loadTheme(shipped);
        check(t.notes.empty() && t.width == plain.width && t.height == plain.height && t.fontSize == plain.fontSize &&
                  t.titleSize == plain.titleSize && t.rounding == plain.rounding && t.title == plain.title, "the shipped theme is the plain look");
        for (std::size_t i = 0; i < kParts; ++i)
            check(t.colours[i].r == plain.colours[i].r && t.colours[i].g == plain.colours[i].g && t.colours[i].b == plain.colours[i].b &&
                      t.colours[i].a == plain.colours[i].a, std::string("shipped colour ") + partName(static_cast<Part>(i)));
    }
    put(dir / "bg.png", "x");
    put(dir / "theme.ini", "[colours]\naccent = #11223344\ntext = red\n[layout]\nwidth = 900\nheight = 99999\ntitle =\n"
                           "[pictures]\nbackground = bg.png\nlogo = ../secret.png\n[font]\nfile = C:\\Windows\\Fonts\\arial.ttf\n");
    const Theme t = loadTheme(dir);
    check(t.colours[Accent].r == 0x11 && t.colours[Accent].a == 0x44 && t.width == 900 && t.title.empty(), "a theme's own values");
    check(t.background == dir / "bg.png", "a theme's own picture");
    check(t.notes.size() == 4u && t.height == plain.height && t.logo.empty() && t.font.empty() && t.colours[Text].r == plain.colours[Text].r,
          "unusable values and files outside the folder: the built-in ones, with a note each");
    put(dir / "theme.ini", std::string("\0", 1));
    check(loadTheme(dir).notes.size() == 1u, "a broken theme file");
}

// A small ISO 9660 image: root with SYSTEM.CNF, SLUS_200.15 and the folder IOP with one file.
static std::string smallIso(const std::string &cnf, const std::string &mainFile, const std::string &irx)
{
    std::string iso(30u * 2048u, '\0');
    const auto le = [](std::uint32_t v) { std::string s; for (int i = 0; i < 4; ++i) s += static_cast<char>(v >> (8 * i)); return s; };
    const auto record = [&](const std::string &name, std::uint32_t sector, std::uint32_t size, bool folder)
    {
        std::string r(33, '\0');
        r.replace(2, 4, le(sector));
        r.replace(10, 4, le(size));
        r[25] = folder ? 2 : 0;
        r[32] = static_cast<char>(name.size());
        r += name;
        if (r.size() % 2u)
            r += '\0';
        r[0] = static_cast<char>(r.size());
        return r;
    };
    const auto at = [&](std::size_t sector, const std::string &s) { iso.replace(sector * 2048u, s.size(), s); };
    std::string pvd(2048, '\0');
    pvd.replace(0, 6, "\1CD001");
    pvd[129] = 8;
    pvd.replace(156, 34, record(std::string(1, '\0'), 20, 4096, true));
    at(16, pvd);
    at(20, record(std::string(1, '\0'), 20, 4096, true) + record("\1", 20, 4096, true) + record("SYSTEM.CNF;1", 24, static_cast<std::uint32_t>(cnf.size()), false));
    at(21, record("IOP", 22, 2048, true) + record("SLUS_200.15;1", 25, static_cast<std::uint32_t>(mainFile.size()), false)); // the second sector of the folder
    at(22, record("LIBSD.IRX;1", 28, static_cast<std::uint32_t>(irx.size()), false));
    at(24, cnf);
    at(25, mainFile);
    at(28, irx);
    return iso;
}

static void extractTests()
{
    const fs::path dir = fresh("extract");
    const std::string cnf = "BOOT2 = cdrom0:\\SLUS_200.15;1\r\n", mainFile(5000, 'm'), irx = "irx bytes";
    const DiscFile list[] = {{"SYSTEM.CNF", cnf.size()}, {"SLUS_200.15", 5000u}, {"IOP/LIBSD.IRX", irx.size()}};
    const std::string good = smallIso(cnf, mainFile, irx);
    put(dir / "good.iso", good);
    std::string why;
    IsoImage iso;
    check(iso.open(dir / "good.iso", &why), "a small image opens: " + why);
    check(iso.find("iop/libsd.irx") && iso.find("IOP")->folder && !iso.find("IOP/NOPE") && !iso.find("SYSTEM.CNF/X") && !iso.find("LIBSD.IRX"), "names are found where they are");

    std::uint64_t last = 0, total = 0;
    const OnProgress go = [&](const Progress &p) { check(p.done >= last && p.done <= p.total, "progress only grows"); last = p.done; total = p.total; return true; };
    const auto whole = [&](const fs::path &f) { return take(f / "SYSTEM.CNF") == cnf && take(f / "SLUS_200.15") == mainFile && take(f / "IOP/LIBSD.IRX") == irx; };
    check(extractGame(dir / "good.iso", dir / "a b" / "c", go, &why, list) == Extracted::Done && whole(dir / "a b" / "c"), "an image is copied out: " + why);
    check(last == total && total == cnf.size() + 5000u + irx.size(), "progress reaches the end");
    last = 0;
    check(extractGame(dir / "a b" / "c", dir / "copy", go, &why, list) == Extracted::Done && whole(dir / "copy"), "a folder or drive is copied too");
    check(extractGame(dir / "copy", dir / "copy", go, &why, list) == Extracted::Failed && whole(dir / "copy"), "not onto itself");

    // stopped in the middle, then finished; a memory card there stays
    put(dir / "stop" / "mc0" / "save", "card");
    check(extractGame(dir / "good.iso", dir / "stop", [](const Progress &p) { return p.done < 1000u; }, &why, list) == Extracted::Stopped, "stopped");
    check(fs::exists(dir / "stop/SYSTEM.CNF") && !fs::exists(dir / "stop/SLUS_200.15") && !fs::exists(dir / "stop/SLUS_200.15.part"), "no half file is left");
    put(dir / "stop" / "IOP" / "LIBSD.IRX.part", "left over from a power cut");
    last = 0;
    check(extractGame(dir / "good.iso", dir / "stop", go, &why, list) == Extracted::Done && whole(dir / "stop") && take(dir / "stop/mc0/save") == "card", "and finished later");
    check(!fs::exists(dir / "stop/IOP/LIBSD.IRX.part"), "the left-over is gone");

    const auto fails = [&](const fs::path &from, const fs::path &to, const char *what)
    {
        why.clear();
        const bool ok = extractGame(from, to, [](const Progress &) { return true; }, &why, list) == Extracted::Failed && !why.empty();
        check(ok, std::string("refused with a reason: ") + what);
    };
    put(dir / "other" / "SLUS_200.15", "mine");
    fails(dir / "good.iso", dir / "other", "another file of that name is there");
    check(take(dir / "other/SLUS_200.15") == "mine" && !fs::exists(dir / "other/SYSTEM.CNF"), "and nothing was written");
    fails(dir / "none.iso", dir / "x", "no such image");
    put(dir / "bad.iso", "hello");
    fails(dir / "bad.iso", dir / "x", "no image");
    put(dir / "raw.bin", std::string("\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\0", 12) + std::string(50000, 'x'));
    fails(dir / "raw.bin", dir / "x", "a raw image");
    check(why.find("BIN") != std::string::npos, "and it says so");
    struct { const char *file; std::string start; const char *word; } kinds[] = {
        {"a.chd", "MComprHD", "chdman"}, {"a.cso", "CISO", "CSO"}, {"a.zso", "ZISO", "ZSO"}, {"a.zip", "PK\x03\x04", "unpack"},
        {"a.7z", "7z\xBC\xAF\x27\x1C", "7z"}, {"a.rar", "Rar!", "RAR"}, {"a.gz", "\x1F\x8B", "GZ"}, {"a.cue", "FILE \"a.bin\" BINARY", "CUE"},
        {"a.mdf", "something else", "convert"}};
    for (const auto &k : kinds)
    {
        put(dir / k.file, k.start + std::string(40000, 'x'));
        fails(dir / k.file, dir / "x", k.file);
        check(why.find(k.word) != std::string::npos && why.find("ISO") != std::string::npos, std::string(k.file) + " is named, and what to do: " + why);
    }
    put(dir / "good.bin", good); // a BIN with plain 2,048-byte sectors is an ISO by another name
    check(iso.open(dir / "good.bin", &why), "a BIN that is really an ISO is taken");
    put(dir / "cut.iso", good.substr(0, 26u * 2048u));
    fails(dir / "cut.iso", dir / "cut", "an image that was cut short");
    check(!fs::exists(dir / "cut/SLUS_200.15") && !fs::exists(dir / "cut/SLUS_200.15.part"), "and no half file");
    put(dir / "eu.iso", smallIso("BOOT2 = cdrom0:\\SLES_500.51;1\r\n", mainFile, irx));
    fails(dir / "eu.iso", dir / "x", "another region");
    put(dir / "size.iso", smallIso(cnf, mainFile + "x", irx));
    fails(dir / "size.iso", dir / "x", "a file of the wrong size");
    fails(dir / "good.iso", dir / pathFromUtf8("\xC3\xA9"), "letters the game cannot take yet");
    check(!fs::exists(dir / "x"), "a refused source makes no folder");
    // damaged folder records: every byte of the root folder in turn set to 0xFF; it may fail, it must not crash
    for (std::size_t i = 0; i < 260u; ++i)
    {
        std::string b = good;
        b[(i < 130u ? 20u : 21u) * 2048u + i % 130u] = '\xFF';
        put(dir / "f.iso", b);
        IsoImage f;
        if (f.open(dir / "f.iso", &why))
            for (const DiscFile &d : list)
                if (const auto e = f.find(d.path))
                {
                    char c;
                    (void)f.read(e->offset, &c, 1);
                }
    }
    check(true, "damaged folders are survived");
}

int wmain(int argc, wchar_t **argv)
{
    if (argc > 2 && std::wstring_view(argv[1]) == L"--check-folder")
    {
        const auto f = checkGameFiles(argv[2], Use::Disc, false);
        for (const Finding &x : f)
            std::printf("%s\n", x.message.c_str());
        std::printf("%zu finding(s)\n", f.size());
        for (const auto &d : findDiscDrives())
            std::printf("disc drive with the game: %s\n", utf8(d).c_str());
        return f.empty() ? 0 : 1;
    }
    if (argc > 3 && std::wstring_view(argv[1]) == L"--extract")
    {
        std::string why;
        const auto r = extractGame(argv[2], argv[3], [](const Progress &) { return true; }, &why);
        std::printf("%s %s\n", r == Extracted::Done ? "done" : "failed", why.c_str());
        return r == Extracted::Done ? 0 : 1;
    }
    if (argc > 2 && std::wstring_view(argv[1]) == L"--supported")
    {
        Settings s;
        s.load(L"");
        for (const Page &p : settingPages(s, supportedVariables(argv[2]), {}, {}))
            for (const Row &r : p.rows)
                std::printf("%s: %s (%s)\n", p.name.c_str(), r.label.c_str(), r.setting->variable);
        return 0;
    }
    if (argc > 3 && std::wstring_view(argv[1]) == L"--judge")
    {
        const Verdict v = judge({true, static_cast<std::uint32_t>(wcstoul(argv[3], nullptr, 0)), 0u}, take(argv[2]));
        std::printf("%s | %s | %s\n", v.crashed ? "CRASH" : "normal", v.reason.c_str(), v.lastError.c_str());
        return 0;
    }
    const fs::path build = fs::absolute(argv[0]).parent_path();
    g_root = build / ("test_files_" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(g_root);
    iniTests();
    valueTests();
    fileTests();
    gameFileTests();
    judgeTests();
    watchTests(build);
    viewTests(build);
    extractTests();
    themeTests(fs::exists(build / "theme") ? build / "theme" : fs::path());
    std::error_code ec;
    fs::remove_all(g_root, ec);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
