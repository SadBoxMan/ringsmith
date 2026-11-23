// ER-037: recomp runner for the opcode kernel ELF (docs/recomp_opcodes.md 4.2 A, 4.4 item 3).
// Part of the port (GPL-3.0). setup_runner.ps1 copies this file over ps2xRuntime/src/main.cpp in the harness's own
// PS2Recomp tree (C:\rs\recomp\optest\tree), never in game_build.
//
// It runs the kernel through the normal runtime path (PS2Runtime::initialize / loadELF / run: the same scheduler,
// syscalls and macros the game uses) and adds a watchdog thread that polls guest RAM for the kernel's DONE word,
// writes the result region to a file and ends the process.
//
//   ps2EntryRunner.exe <optest.elf> <dump.bin> [timeout_seconds=30]
//
// Result header (gen_optest.py): RES+0 magic 'OPT1', +4 state ('DONE' at the end), +8 progress, +12 size.

#include "ps2_runtime.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

namespace
{
    constexpr uint32_t kResBase = 0x00180000u;
    constexpr uint32_t kMagic = 0x3154504Fu;
    constexpr uint32_t kDone = 0x454E4F44u;
    constexpr uint32_t kMaxRes = 0x40000u;

    uint32_t rd32(const uint8_t *rdram, uint32_t addr)
    {
        uint32_t v;
        std::memcpy(&v, rdram + addr, 4);
        return v;
    }

    void dumpAndExit(const uint8_t *rdram, const std::string &out, const char *why, double secs)
    {
        uint32_t size = rd32(rdram, kResBase + 12);
        const uint32_t magic = rd32(rdram, kResBase);
        if (magic != kMagic || size < 0x40u || size > kMaxRes)
            size = kMaxRes; // header not written: dump the whole window so the state is visible
        FILE *f = std::fopen(out.c_str(), "wb");
        if (f)
        {
            std::fwrite(rdram + kResBase, 1, size, f);
            std::fclose(f);
        }
        std::cout << "[optest] " << why << " after " << secs << " s: magic=0x" << std::hex << magic
                  << " state=0x" << rd32(rdram, kResBase + 4) << " progress=0x" << rd32(rdram, kResBase + 8)
                  << " size=0x" << size << std::dec << " -> " << out << (f ? "" : " (WRITE FAILED)") << std::endl;
        std::cout.flush();
        std::cerr.flush();
        std::_Exit(f ? 0 : 3);
    }
}

int main(int argc, char *argv[])
{
    if (argc < 3)
    {
        std::cerr << "usage: ps2EntryRunner <optest.elf> <dump.bin> [timeout_seconds]" << std::endl;
        return 2;
    }
    const std::string elf = argv[1];
    const std::string out = argv[2];
    const double timeout = (argc > 3) ? std::atof(argv[3]) : 30.0;

    try
    {
        PS2Runtime runtime;
        if (!runtime.initialize("ER-037 optest"))
        {
            std::cerr << "Failed to initialize PS2 runtime" << std::endl;
            return 1;
        }
        if (!runtime.loadELF(elf))
        {
            std::cerr << "Failed to load ELF file: " << elf << std::endl;
            return 1;
        }
        const uint8_t *rdram = runtime.memory().getRDRAM();
        std::thread watchdog([rdram, out, timeout]()
                             {
            const auto t0 = std::chrono::steady_clock::now();
            uint32_t lastProgress = 0xFFFFFFFFu;
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                const uint32_t progress = rd32(rdram, kResBase + 8);
                if (progress != lastProgress)
                {
                    std::cout << "[optest] t=" << secs << " progress=0x" << std::hex << progress << std::dec << std::endl;
                    lastProgress = progress;
                }
                if (rd32(rdram, kResBase) == kMagic && rd32(rdram, kResBase + 4) == kDone)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    dumpAndExit(rdram, out, "DONE", secs);
                }
                if (secs > timeout)
                    dumpAndExit(rdram, out, "TIMEOUT", secs);
            } });
        watchdog.detach();
        runtime.run();
        std::cerr << "[optest] runtime returned before DONE" << std::endl;
        dumpAndExit(rdram, out, "RETURNED", -1.0);
    }
    catch (const std::exception &e)
    {
        std::cerr << "[optest] fatal exception: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "[optest] fatal exception: unknown" << std::endl;
    }
    std::cout.flush();
    std::cerr.flush();
    std::_Exit(1);
}
