// Ringsmith launcher (ER-424): see run.h.
#include "run.h"
#include "gamefiles.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>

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
constexpr std::size_t kLogRead = 64u * 1024u * 1024u;
constexpr std::size_t kLogKept = 2u * 1024u * 1024u; // in a crash file: the log's start and end

std::string hex(std::uint32_t v)
{
    char b[16];
    std::snprintf(b, sizeof(b), "0x%08X", v);
    return b;
}

std::string lineAt(std::string_view log, std::size_t at)
{
    const auto end = log.find_first_of("\r\n", at);
    std::string out = trimmed(log.substr(at, std::min<std::size_t>(end == std::string_view::npos ? end : end - at, 300u)));
    return out;
}

// What the codes mean, in the player's words.
const char *codeWords(std::uint32_t code)
{
    switch (code)
    {
    case 0xC0000005u: return "The game used memory it must not use (an access violation).";
    case 0xC000001Du: return "The processor does not know an instruction the game uses.";
    case 0xC0000094u: return "The game divided by zero.";
    case 0xC00000FDu: return "The game ran out of stack space.";
    case 0xC0000017u: return "Windows had no memory left for the game.";
    case 0xC0000374u: return "The game's memory was damaged (heap corruption).";
    case 0xC0000409u: return "The game stopped itself after finding an internal error.";
    case 0xC0000135u: return "A DLL file is missing beside the game program.";
    case 0xC0000139u: return "A DLL file beside the game program is the wrong version.";
    case 0xC000007Bu: return "A DLL file beside the game program is damaged or of the wrong kind.";
    case 0xC0000142u: return "A DLL file beside the game program could not start.";
    case 0xE06D7363u: return "The game stopped on an error it did not handle.";
    case 3u: return "The game stopped itself after an error it could not handle.";
    default: return nullptr;
    }
}
} // namespace

Folders::Folders(const fs::path &settingsFile)
    : base(settingsFile.parent_path()), logs(base / "logs"), crashes(base / "crashes"), cache(base / "cache")
{
}

Verdict judge(const Ended &e, std::string_view log)
{
    Verdict v;
    if (!e.started)
    {
        v.crashed = true;
        v.reason = "Windows could not start the game program (error " + std::to_string(e.code) + ").";
        return v;
    }
    // Text the runtime prints when it gives up (src/main.cpp, ps2_runtime.cpp). Looked for anywhere: some log lines
    // end without a line break. After a window close the game is being stopped on purpose, so nothing later counts.
    static constexpr const char *kErrors[] = {"Error during program execution", "[main] fatal exception",
                                              "[terminate] ", "Failed to initialize PS2", "Failed to load ELF",
                                              "Failed to open ELF", "Failed to bind runtime"};
    const auto closed = log.find("[run] window close requested");
    const std::string_view before = log.substr(0, closed);
    std::size_t at = std::string_view::npos;
    for (const char *t : kErrors)
        if (const auto p = before.rfind(t); p != std::string_view::npos && (at == std::string_view::npos || p > at))
            at = p;
    if (at != std::string_view::npos)
        v.lastError = lineAt(before, at);

    if (e.code != 0u)
    {
        v.crashed = true;
        if (const char *w = codeWords(e.code))
            v.reason = w;
        else if (!v.lastError.empty())
            v.reason = "The game stopped on an error.";
        else if (e.code == 1u)
            v.reason = "The game ended with an error, or was ended from outside (for example by the Task Manager).";
        else
            v.reason = "The game ended with the unknown code " + hex(e.code) + ".";
    }
    else if (!v.lastError.empty())
    {
        v.crashed = true;
        v.reason = "The game stopped on an error.";
    }
    else if (closed == std::string_view::npos && log.find("Game thread returned") != std::string_view::npos)
    {
        v.crashed = true;
        v.reason = "The game stopped by itself, without an error message.";
    }
    if (!v.crashed)
        v.lastError.clear();
    return v;
}

std::string softwareFallback(std::string_view log)
{
    constexpr std::string_view start = "the Hardware renderer did not start: ";
    const auto line = log.find("[er277] renderer: software");
    if (line == std::string_view::npos)
        return {};
    const std::string text = lineAt(log, line);
    const auto why = text.find(start);
    if (why == std::string::npos)
        return {};
    std::string out = text.substr(why + start.size());
    if (!out.empty() && out.back() == ')')
        out.pop_back();
    return out.empty() ? "no reason given" : out;
}

namespace
{
constexpr const wchar_t *kLockName = L"Local\\RingsmithGameRunning";
}

RunLock::RunLock()
{
    m_handle = CreateMutexW(nullptr, FALSE, kLockName);
    if (m_handle && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(m_handle);
        m_handle = nullptr;
    }
}

RunLock::~RunLock()
{
    if (m_handle)
        CloseHandle(m_handle);
}

bool gameIsRunning()
{
    const HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, kLockName);
    if (h)
        CloseHandle(h);
    return h != nullptr;
}

Ended runGame(const Settings &s)
{
    Ended out;
    const Folders dirs(s.file());
    std::error_code ec;
    fs::create_directories(dirs.logs, ec);
    fs::create_directories(dirs.cache, ec);
    fs::rename(dirs.lastLog(), dirs.previousLog(), ec); // replaces the one before

    const fs::path files = pathFromUtf8(s.value(*findSetting("game", "files")));
    fs::path program = pathFromUtf8(s.value(*findSetting("game", "program")));
    if (program.is_relative())
        program = dirs.base / program;

    // The child's environment: ours, plus what the file sets and the environment does not.
    std::map<std::wstring, std::wstring, bool (*)(const std::wstring &, const std::wstring &)> env(
        [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    if (wchar_t *block = GetEnvironmentStringsW())
    {
        for (const wchar_t *p = block; *p; p += wcslen(p) + 1)
        {
            const std::wstring one(p);
            if (const auto eq = one.find(L'=', 1); eq != std::wstring::npos) // "=C:=C:\..." entries keep their first '='
                env[one.substr(0, eq)] = one.substr(eq + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    const Environment mine = processEnvironment();
    for (const auto &[name, value] : s.variables(mine))
        env[std::wstring(name.begin(), name.end())] = std::wstring(value.begin(), value.end());
    env[L"PS2X_SETTINGS"] = s.file().wstring(); // read by the game from ER-427 on
    if (!mine("PS2X_GS_HW_PIPECACHE"))
        env[L"PS2X_GS_HW_PIPECACHE"] = (dirs.cache / "shaders.bin").wstring();
    std::wstring block;
    for (const auto &[k, v] : env)
        block += k + L"=" + v + L'\0';
    block += L'\0';

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE log = CreateFileW(dirs.lastLog().c_str(), FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    if (log == INVALID_HANDLE_VALUE) // no log is no reason not to play
        log = nul;

    // Only these handles go to the game.
    HANDLE pass[2] = {log, nul};
    const DWORD passCount = log == nul ? 1u : 2u;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> room(size);
    auto *list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdOutput = log;
    si.StartupInfo.hStdError = log;
    const bool haveList = InitializeProcThreadAttributeList(list, 1, 0, &size) != 0 &&
                          UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, passCount * sizeof(HANDLE), nullptr, nullptr) != 0;
    si.lpAttributeList = haveList ? list : nullptr;

    std::wstring command = L"\"" + program.wstring() + L"\" \"" + (files / kMainFile).wstring() + L"\"";
    const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); // the game inherits it: our window, not Windows' own
    PROCESS_INFORMATION pi{};
    const ULONGLONG t0 = GetTickCount64();
    const BOOL ok = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (haveList ? EXTENDED_STARTUPINFO_PRESENT : 0u),
                                   block.data(), files.c_str(), &si.StartupInfo, &pi);
    const DWORD error = ok ? 0u : GetLastError();
    SetErrorMode(oldMode);
    if (haveList)
        DeleteProcThreadAttributeList(list);
    if (log != nul)
        CloseHandle(log);
    CloseHandle(nul);
    if (!ok)
    {
        out.code = error;
        return out;
    }
    CloseHandle(pi.hThread);
    out.started = true;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    out.code = code;
    out.seconds = static_cast<std::uint32_t>((GetTickCount64() - t0) / 1000u);
    return out;
}

// ---------------------------------------------------------------- crash list

std::vector<Crash> listCrashes(const Folders &f)
{
    std::vector<Crash> out;
    std::error_code ec;
    for (fs::directory_iterator it(f.crashes, ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = utf8(it->path().filename());
        if (name.rfind("crash_", 0) != 0 || it->path().extension() != ".txt")
            continue;
        Crash c;
        c.file = it->path();
        const std::string head = readFile(c.file, 4096u).value_or("");
        const auto field = [&](const char *key) -> std::string
        {
            const auto at = head.find(key);
            return at == std::string::npos ? std::string() : lineAt(head, at + std::char_traits<char>::length(key));
        };
        c.time = field("Time: ");
        c.reason = field("Reason: ");
        out.push_back(std::move(c));
    }
    // crash_<date>_<time>.txt, then -2, -3 for more in the same second
    const auto order = [](const Crash &c)
    {
        const std::string stem = utf8(c.file.stem());
        constexpr std::size_t n = sizeof("crash_2026-12-12_14-30-05") - 1u;
        return std::pair{stem.substr(0, n), stem.size() > n + 1u ? std::atoi(stem.c_str() + n + 1u) : 1};
    };
    std::sort(out.begin(), out.end(), [&](const Crash &a, const Crash &b) { return order(a) > order(b); });
    return out;
}

bool deleteCrash(const Folders &f, const Crash &c)
{
    std::error_code ec;
    if (c.file.parent_path() != f.crashes) // only files of the list
        return false;
    return fs::remove(c.file, ec);
}

fs::path recordCrash(const Settings &s, const Ended &e, const Verdict &v)
{
    const Folders dirs(s.file());
    std::error_code ec;
    fs::create_directories(dirs.crashes, ec);
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_s(&t, &now);
    char stamp[32], shown[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &t);
    std::strftime(shown, sizeof(shown), "%Y-%m-%d %H:%M:%S", &t);

    std::string text = "Ringsmith crash log\nTime: " + std::string(shown) + "\nReason: " + v.reason + "\n";
    text += "Last error: " + (v.lastError.empty() ? std::string("none") : v.lastError) + "\n";
    text += e.started ? "Exit code: " + hex(e.code) + " after " + std::to_string(e.seconds) + " s\n"
                      : "Windows error: " + std::to_string(e.code) + "\n";
    text += "\n-- Settings --\n";
    const Environment env = processEnvironment();
    for (const Setting &x : allSettings())
    {
        const auto o = s.overriddenBy(x, env);
        text += std::string(x.section) + "." + x.key + " = " + (o ? *o + " (from " + x.variable + ")" : s.value(x)) + "\n";
    }
    text += "\n-- The game's log --\n";
    const std::string log = readFile(dirs.lastLog(), kLogRead).value_or("(no log)");
    if (log.size() <= kLogKept)
        text += log;
    else
        text += log.substr(0, kLogKept / 2u) + "\n[... " + std::to_string(log.size() - kLogKept) + " bytes left out ...]\n" +
                log.substr(log.size() - kLogKept / 2u);

    const fs::path file = freeName(dirs.crashes / ("crash_" + std::string(stamp) + ".txt"));
    if (!writeFileSwapped(file, text))
        return {};
    const auto all = listCrashes(dirs);
    for (std::size_t i = kCrashesKept; i < all.size(); ++i)
        deleteCrash(dirs, all[i]);
    return file;
}
} // namespace ringsmith
