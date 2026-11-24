# ER-178 local change to PS2Recomp: native host pads (description only)

This file describes, in our own words, the fifteenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-178 on Mon 23 Nov 2026. It changes three runtime files and the runtime's CMake file, and adds two runtime
files. The diff is `patches/er178_native_pads.patch` (working copy `C:\rs\recomp\patches\er178_native_pads.patch`).
Kind: feature, the default pad path; `PS2X_PAD=raylib` runs the runtime's original pad code unchanged.

What it does, the mapping, the options and what was tested: `docs/controls.md`; the run: `docs/recomp_spike.md`
section 20.

## Files

| File | Change |
|---|---|
| `ps2xRuntime/include/runtime/ps2_host_pads.h` (new) | the host-pad interface: `read()` (the pad pressed last, as DualShock 2 bits, sticks, trigger travel), `analogToggleCount()`, `setMotors()`; free of `<windows.h>` and raylib.h, which clash |
| `ps2xRuntime/src/lib/ps2_host_pads.cpp` (new) | Windows: Sony pads over HID (enumerator thread every 2 s, a reader thread per pad, a vibration writer thread with the Bluetooth CRC), Xbox pads over XInput loaded at run time (Guide through ordinal 100 when present), the "pressed last" choice, motors stopped at exit; other systems: stubs (no pad) |
| `ps2xRuntime/include/runtime/ps2_pad.h`, `src/lib/ps2_pad.cpp` | `PSPadBackend::nativeMode()` (`PS2X_PAD`), `readStateNative()` (host pad + keyboard, pressure bytes 8..19 in libpad's order), `consumeAnalogToggle()`, `setMotors()`; the original raylib code is kept as it was below the new branch |
| `ps2xRuntime/src/lib/Kernel/Stubs/Pad.cpp` | on the native path only: `readPadPortDataNative()` (ANALOG flips the mode unless locked, mode 0x41 / 0x73 / 0x79, sticks only in analog mode, pressure gated by the `scePadSetButtonInfo` mask, EX stick-as-d-pad), `scePadSetMainMode` keeps the lock, `scePadSetButtonInfo` turns pressure on / off, `scePadSetActAlign` / `scePadSetActDirect` drive the motors, `scePadPortClose` / `scePadEnd` stop them, `scePadPortOpen` applies `PS2X_PAD_START_ANALOG`; `[pad]` lines on stdout |
| `ps2xRuntime/CMakeLists.txt` | `ps2_host_pads.cpp` in `ps2_runtime`; `hid` and `setupapi` linked on Windows |

## To reproduce

1. Apply patches 1 to 14 in the order of `patches/README.md`, then `er178_native_pads.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -ruN` with the files' CRLF line ends, like patches 12 and 14). SHA-1 79629ce5....
   Checked: applies to copies of the after-14 files giving `game_build`'s six files byte for byte, and
   reverse-applies on `game_build`. The originals are in `C:\rs\recomp\work_er178\a\`.
2. Build with `tools/recomp/build_game.bat` (the CMake change rebuilds everything once).
