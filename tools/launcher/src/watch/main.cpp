// Ringsmith (ER-424): ringsmith_watch.exe. Starts the game for the launcher, sleeps until it ends and, after a crash,
// saves the log and says briefly what happened. No window of its own until then, no raylib, no OpenGL. GPL-3.0.
//   ringsmith_watch.exe <settings file> [--quiet]     (--quiet: no message, for tests)
// Exit code: 0 the game ended normally, 1 it crashed, 2 wrong use, 3 a game is already running.
#include "../core/run.h"

#include <windows.h>
#include <shellapi.h>

using namespace ringsmith;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 2)
        return 2;
    const std::filesystem::path file = std::filesystem::absolute(argv[1]);
    const bool quiet = argc > 2 && std::wstring_view(argv[2]) == L"--quiet";
    LocalFree(argv);

    Settings settings;
    settings.load(file);
    Ended ended;
    Verdict verdict;
    {
        const RunLock lock; // free again before the message, so that the player can start the game once more
        if (!lock.held())
            return 3;
        ended = runGame(settings);
    }
    verdict = judge(ended, readFile(Folders(file).lastLog(), 64u * 1024u * 1024u).value_or(""));
    if (!verdict.crashed)
        return 0;
    const std::filesystem::path log = recordCrash(settings, ended, verdict);
    if (!quiet)
    {
        std::string text = "Eternal Ring stopped unexpectedly.\n\n" + verdict.reason;
        if (!verdict.lastError.empty())
            text += "\n\nThe game's last message:\n" + verdict.lastError;
        text += log.empty() ? "\n\nThe crash log could not be saved." : "\n\nA crash log was saved. Open it now?";
        std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), static_cast<int>(wide.size()));
        const UINT buttons = log.empty() ? MB_OK : MB_YESNO;
        if (MessageBoxW(nullptr, wide.c_str(), L"Ringsmith", buttons | MB_ICONERROR | MB_SETFOREGROUND) == IDYES)
            ShellExecuteW(nullptr, L"open", log.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    return 1;
}
