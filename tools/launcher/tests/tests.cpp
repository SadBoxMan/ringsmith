// ER-424: offline tests of the launcher's core. No window, no GPU, no game. Everything is written below a fresh folder
// in the build folder. Options:
//   --check-folder <folder>   only looks at a real game folder (reads, never writes) and prints what it finds
//   --judge <log> <code>      prints the verdict on a real log
#include "../src/core/gamefiles.h"
#include "../src/core/run.h"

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
         "PS2X_ASPECT=4:3 PS2X_FILTER=crisp PS2X_VSYNC=0 PS2X_AUDIO=1 PS2X_VOLUME=100 PS2X_PAD_START_ANALOG=0 "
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
    std::error_code ec;
    fs::remove_all(g_root, ec);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
