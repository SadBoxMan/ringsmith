# ER-257 local change to PS2Recomp: VU1 run capture and offline replay (description only)

This file describes, in our own words, the twenty-first local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-257 (ER-139's build card 1, the design's "ER-139a") on Thu 26 Nov 2026. It changes four
runtime files and the runtime's CMake file, and adds two runtime files and one tool. The diff is
`patches/er139_vu1_capture.patch` (working copy `C:\rs\recomp\patches\er139_vu1_capture.patch`). Kind: diagnostic,
off by default. With `PS2X_VU1_CAPTURE` unset the game runs as before: the only extra work is one test of a plain
`bool` per VU1 run (in `execute` / `resume` / `run`), per XGKICK submit and per VIF1 `MPG`; no result changes.

Findings, runs and numbers: `docs/recomp_spike.md` section 29. Design: `docs/vu1_recomp_design.md` (section 6.1
proof 3, section 8 card ER-139a, open questions Q1-Q3).

## What it is for

A capture is a stretch of game frames of VU1 runs, recorded inside the running port, that the offline tool
`er139_vu1_replay` feeds again through the same `VU1Interpreter::run`, as often as wanted, without the game, the EE,
VIF1, the GS or the IOP. Each replayed run must end exactly as the live run did: the whole interpreter state, the
16 KiB of VU1 data memory, and every PATH1 (XGKICK) packet, byte for byte and in order. So:

- the interpreter can be timed per program offline, deterministically (runs, VU cycles and ms per program and entry);
- a build option (ER-145's `PS2X_RUNTIME_LTCG` / `PS2X_RUNTIME_AVX2`) can be proven not to change a single VU1 bit;
- ER-139's later cards (ER-258's helpers and runtime side, ER-259's generated code) get thousands of real runs to
  compare against, run by run.

## To reproduce

1. Apply patches 1 to 20 in the order of `patches/README.md`, then `er139_vu1_capture.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -ruN` with the files' own line ends: CRLF except `ps2_runtime.cpp`, like patch 14).
2. Build the game with `tools/recomp/build_game.bat` (`ps2_vu1.h` is included by `ps2_runtime.h`, so every generated
   file recompiles once), and the replay tool with `tools/recomp/build_vu1_replay.bat`. Its CMake target
   `er139_vu1_replay` is `EXCLUDE_FROM_ALL` and links the same `ps2_runtime` library as the game, so it runs the very
   object code the game runs (RelWithDebInfo, `/Ob2`, `/fp:precise`). `build_vu1_replay.bat ON OFF` (LTCG) or
   `OFF ON` (AVX2) builds it in a separate tree (`out\vu1_ltcg<ON|OFF>_avx2<ON|OFF>`) with ER-145's options, so the
   game's tree and its CMake cache stay as they are. Call the `.bat` from a path without spaces, or quote it whole
   (`cmd.exe /c "<path>" ON OFF` splits at the space in `Project Ringsmith`).

## Using it

| Step | How |
|---|---|
| Turn it on | `PS2X_VU1_CAPTURE=<folder>` (Ringsmith: `E:\Claude\Project Ringsmith\captures\vu1`; captures are game data, never in git). `PS2X_VU1_CAPTURE_FRAMES=N` (1 to 600, default 1) game frames per capture. `C:\rs\recomp\scripts\er257_run.ps1 -Vu1 <folder> -Vu1Frames N` sets both |
| Statistics (no arming needed) | Every 600 guest VBlank ticks (10 s of guest time) one stderr line `[er139] stats ticks A-B, frames F: runs R, VU cycles C, host ms T (per frame: ...); 0x1000 MSCAL r runs c cyc t ms p pkts b B; ...`: per program window and entry kind. A frame = one DISPFB1 change seen at a run start (as ER-142's swap) |
| Uploads | Every VIF1 `MPG`: `[er139] MPG k: VU1 0x1000, 1336 bytes (167 pairs), generation g, SHA-256 ..., source RDRAM 0x... / not in RDRAM (a DMA copy), same bytes in RDRAM at n place(s) 0x..., VBlank tick t`. Every change of the micro memory seen at a run start (any writer: VIF1 `MPG` or an EE store) prints `[er139] micro memory window 0x1000 changed (generation g), SHA-256 of its 4 KiB ...` |
| Arm a capture | F9 in the game window (the same key arms ER-142's GS capture when `PS2X_GS_CAPTURE` is set), or `PS2X_VU1_CAPTURE_AT=<guest VBlank tick>`. It starts at the first VU1 run after the next DISPFB1 change and stops at the N-th change after that: `[er139] VU1 capture K started at VBlank tick t: <file>` / `written: <file>, R runs, N frame(s), B bytes` |
| Replay | `er139_vu1_replay <file> [--repeat N] [--quiet] [--max-report N]`: N passes (default 3) over every run; prints the micro memory images, the MPG records, a table per program window and entry kind (runs, runs per frame, VU cycles, cycles per run min-max, replay ms, us per run, live ms, packets, packet KiB), the entry pcs, totals per frame, the `PS2X_SPEEDUPS` mode and its violations, and `result: N pass(es) x R runs, D runs with differences (state s, data d, packets p)`. Exit 0 = every run of every pass equal to the live run (and no ER-104 check violation), 1 = a difference, 2 = file or usage error. The first differences are named: the state field (for example `flag.status[3] byte 1`), the first differing data address, the packet count |
| A/B | Build A, replay; build B (another option, or `PS2X_SPEEDUPS=0` / `check`), replay the same file: the result must stay 0 differences, the ms are the comparison |

## What is recorded

`VU1Interpreter::run` is the single place both `MSCAL` (`execute`) and `MSCNT` (`resume`) end in, synchronously on
the game thread. The hooks sit there (entry and exit, VU1 only: the class also runs VU0 micro mode, which is not
recorded), in `finishXgkick` (the PATH1 submit) and in VIF1's `MPG`.

| Part | Content |
|---|---|
| Entry state | The whole interpreter state at `run`'s entry, field by field (never padding): every `VU1State` field, the flag / FDIV / EFU / store / VF / VI / ACC queues, the XGKICK state (with only the packet bytes it copied so far), the ready-cycle and latest-write arrays, `m_cycle`, the write sequence, the EFU resource, the working clip, the current upper instruction, the old-VI branch backup, the stop and halt flags, and ER-104's next-commit hint. Not recorded: the unit, the decoded-code cache (derived from micro memory), the run's pointers |
| Entry data | The 16 KiB of VU1 data memory, as a delta against the previous recorded run's exit data (the first run of a capture: in full) |
| Micro memory | A full 16 KiB image at the start of a capture and whenever it changed (checked when the code generation counter moved) |
| Exit | The same state blob at `run`'s exit, the data memory as a delta against the entry data, every PATH1 packet the run submitted (size and bytes, in order), the live host time of the run |

## File format, version 1 (`.er139vu`, little-endian)

| Field | Bytes |
|---|---|
| magic `ER139VU1` | 8 |
| format version (1) | u32 |
| layout fingerprint: fields visited, their bytes (without the packet), `sizeof(VU1State)` | 3 x u32 |
| meta text (`key=value` lines: writer, local time, `PS2X_SPEEDUPS`, frames, start tick) | u32 length + text |
| records | to the end of the file |

Each record: u8 kind, u32 payload length, payload.

| Kind | Payload |
|---|---|
| 1 Code | u64 code generation, u32 size, the micro memory bytes |
| 2 Run | u64 index, u8 entry (1 MSCAL, 2 MSCNT, 0 other), u32 maxCycles, codeSize, dataSize, u64 VBlank tick, u32 frame (since the capture start), u64 code generation, u32 + entry state blob, entry data delta, u32 + exit state blob, exit data delta, u64 live host ns, u32 packet count, per packet u32 size + bytes |
| 3 Mpg | u32 VU address, u32 bytes, u32 RDRAM source (`0xFFFFFFFF` = not in RDRAM), u64 code generation, 32-byte SHA-256 |
| 4 End | u64 runs, u32 frames |

A data delta: u32 run count, then per run u16 first qword, u16 qword count, the bytes. The state blobs hold the
fields as raw bytes in a fixed order, so a capture is tied to the interpreter's members: the tool refuses a file whose
fingerprint differs from its own build. A change that adds, removes or resizes an interpreter member needs a new
format version and new captures; a change inside the arithmetic does not (and is exactly what the replay tests).

## The changes

| File | Change |
|---|---|
| `src/lib/vu/er139_vu1_capture.h`, `.cpp` (new) | The recorder (`er139::Vu1Capture`), the field-wise state access (`er139::Vu1Access`, a friend of the interpreter), the data deltas, the format constants |
| `include/runtime/ps2_vu1.h` | A forward declaration and `friend struct er139::Vu1Access;` (no member added, no layout change) |
| `src/lib/vu/ps2_vu1_core.cpp` | `execute` / `resume` note the entry kind; `run` calls the recorder at entry and exit; `finishXgkick` hands the packet to the recorder (the replay tool takes it instead of the GS) |
| `src/lib/ps2_vif1_interpreter.cpp` | VIF1 `MPG` logs the upload |
| `src/lib/ps2_runtime.cpp` | F9 arms a VU1 capture (only with `PS2X_VU1_CAPTURE` set) |
| `CMakeLists.txt` | `er139_vu1_capture.cpp` in `ps2_runtime`; target `er139_vu1_replay` (`EXCLUDE_FROM_ALL`), linked `/LTCG` under `PS2X_RUNTIME_LTCG` like `er142_gs_replay` |
| `tools/er139_vu1_replay.cpp` (new) | The replay tool: a real `PS2Memory` (so the decoded-code cache behaves as in the game), a `GS` that is never touched, one interpreter object for all runs |
