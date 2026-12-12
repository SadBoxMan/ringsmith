// ER-424: a stand-in for the game program, so that every way a run can end is tested without the game.
// What to do comes from FAKE_GAME; it is started exactly as the game is (the main file's path as its argument).
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

static void show(const char *name)
{
    const char *v = std::getenv(name);
    std::printf("env %s=%s\n", name, v ? v : "(unset)");
}

static volatile int g_sink = 0;
#pragma warning(push)
#pragma warning(disable : 4717) // meant to run out of stack
static int deep(int n)
{
    volatile char room[4096];
    room[n % 4096] = 1;
    return deep(n + 1) + room[0];
}
#pragma warning(pop)

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string what = std::getenv("FAKE_GAME") ? std::getenv("FAKE_GAME") : "close";
    std::printf("arg %s\n", argc > 1 ? argv[1] : "(none)");
    char cwd[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cwd);
    std::printf("cwd %s\n", cwd);
    for (const char *n : {"PS2X_GS_RENDERER", "PS2X_FPS_TITLE", "PS2X_VSYNC", "PS2X_GS_HW_DEVICE", "PS2X_SETTINGS", "PS2X_GS_HW_PIPECACHE"})
        show(n);
    std::printf("console %s\n", GetConsoleWindow() ? "yes" : "no");

    if (what == "close")
        std::printf("[run] window close requested, breaking out of loopGame thread returned. PC=0x1 RA=0x2");
    else if (what == "close_then_error")
        std::printf("[run] window close requested, breaking out of loopError during program execution: stopping");
    else if (what == "game_error") // the real program ends with code 0 here
        std::fprintf(stderr, "Error during program execution: EE invocation stack space exhausted\n[run] exiting loop");
    else if (what == "returned")
        std::printf("Game thread returned. PC=0x1 RA=0x2\n");
    else if (what == "fatal")
    {
        std::fprintf(stderr, "[main] fatal exception: no disc\n");
        std::_Exit(1);
    }
    else if (what == "killed")
        TerminateProcess(GetCurrentProcess(), 1);
    else if (what == "access")
        *reinterpret_cast<volatile int *>(static_cast<std::uintptr_t>(g_sink)) = 1;
    else if (what == "stack")
        g_sink = deep(0);
    else if (what == "abort")
        std::abort();
    else if (what == "throw")
        RaiseException(0xE06D7363u, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    else if (what == "odd")
        ExitProcess(77);
    else if (what == "long_log")
    {
        const std::string line(99, 'x');
        for (int i = 0; i < 40000; ++i)
            std::printf("%s\n", line.c_str());
        std::fprintf(stderr, "[main] fatal exception: the end\n");
        std::_Exit(1);
    }
    else if (what.rfind("sleep", 0) == 0)
    {
        Sleep(static_cast<DWORD>(std::atoi(what.c_str() + 5)));
        std::printf("[run] window close requested");
    }
    return 0;
}
