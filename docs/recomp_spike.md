# Recomp spike: PS2Recomp on SLUS_200.15 (ER-008)

Written Wed 18 Nov 2026 by ER-008 (Opus 5.5, medium). Work ran Tue 17 Nov 2026, 16:01 Eastern, to Wed 18 Nov,
about 00:45 Eastern (wall clock; the session sat waiting for an answer for several hours of that).
Question: can the existing PS2Recomp static recompiler handle Eternal Ring (US, `SLUS_200.15`) natively on
Windows (no WSL, Docker or hypervisor)? **Short answer: yes, further than expected.** It recompiles every
function with no unhandled instruction, the output compiles and links cleanly with MSVC, and the result boots
into the first movie before it stalls.

No game data and no generated code is in git: the recompiled C++, the configs (they point at game files), the
logs and the disc copy all stay under `C:\rs\recomp\`. Only our helper scripts are in `tools/recomp/`.

**Since ER-110 (Sun 22 Nov 2026) this file lives in the port repository** (`...\Project Ringsmith\Recomp`, remote
ringsmith); the decomp is the sibling repository `..\Decomp` (eternal-ring-decomp). Paths below such as
`build/SLUS_200.15.syms.elf`, `disc/`, `tools/census.py` and `docs/toolchain.md` are the decomp repository's;
`tools/recomp/`, `docs/recomp_opcodes.md` and `patches/` are this one's. The local patches named
`C:\rs\recomp\patches\...` below are also committed in `patches/` (order and apply method in `patches/README.md`).

## 1. Version and licence

| Item | Value |
|---|---|
| Source | https://github.com/ran-j/PS2Recomp, `main` |
| Commit | `e5636981a1c9de368f6b71e819c3dc188dfedbf4` (Fri 23 Oct 2026, "GIF: treat FLG=3 like IMAGE everywhere a GIFtag is parsed (#384)"); still the `HEAD` on 17 Nov 2026 (`git ls-remote`) |
| Licence | GPL-3.0 (see `docs/research.md` §9; "only" vs "or later" still unresolved) |
| Clone | `C:\rs\recomp\PS2Recomp` (clean, built there); `C:\rs\recomp\game_build` (local clone of it, holds the game output and two local edits, section 4.4) |
| Prebuilt binaries | **Correction (ER-018, 18 Nov 2026):** the game build (`ps2EntryRunner`) does use one prebuilt: its CMake `ExternalProject` downloads FFmpeg n7.1 as LGPL Windows DLLs and import libraries (`System233/ffmpeg-msvc-prebuilt`, tag `n7.1-241205`, into `out\game\ThirdParty\ffmpeg-prefix`); the runtime uses it to decode movies (`PS2X_ENABLE_FFMPEG`, ON by default on Windows). The tool build below fetched only source. Original line: none used. All dependencies are fetched as source by CMake `FetchContent`: ELFIO Release_3.12, toml11 v4.4.0, fmt 12.1.0, libdwarf v2.2.0, rabbitizer 1.14.3, nlohmann/json v3.11.3, raylib 5.5, imgui v1.92.7-docking, rlImGui Raylib_5_5 (Studio, not built: SDL 2.32.10, ImGuiColorTextEdit, imgui_club, ImGuiFileDialog). `.gitmodules` does not exist despite the README's `--recurse-submodules` |

## 2. Build on native Windows

Nothing had to be installed. Already on the machine: Visual Studio Community 2022 17.11.35327 with MSVC
14.41.34120, and its bundled CMake 3.29.5-msvc4 and Ninja (`Common7\IDE\CommonExtensions\Microsoft\CMake`). Git
for Windows. (Not on `PATH`: cmake, ninja, cl; the batch files call `vcvars64.bat` and add the bundled tools.)

Script: `tools/recomp/build_ps2recomp.bat` (Release, Ninja, `-j 4`, `PS2X_BUILD_STUDIO=OFF`).

| Step | Result |
|---|---|
| Configure + build Release (281 steps, a few minutes including the dependency fetch; not timed exactly) | `ps2_recomp.exe`, `ps2_analyzer.exe`, `ps2EntryRunner.exe` built, no warnings counted in the log |
| Problem 1 | My first run called the batch file by a relative name through `cmd.exe /c` from Git Bash: "not recognized". Fix: call it by its full path |
| Problem 2: `ps2x_tests.exe` (unit tests) | **MSVC internal compiler error C1001** at `ps2xTest/src/ps2_runtime_kernel_tests.cpp(139)` (a lambda using `_mm_extract_epi64`). Happens in Release (link-time code generation) and in RelWithDebInfo (in `cl` itself). Not fixed in source |
| Workaround for the tests | A Debug build compiles (my script meant to put it in `out\dbg`, but a bad path substitution reconfigured `out\rwdi` as Debug, so the exe is `out\rwdi\ps2xTest\ps2x_tests.exe`). Run: **199 tests passed, 0 failed**, then the run **aborted**: `assert(m_executorThread == std::this_thread::get_id())` in `EeScheduler::assertExecutor()` (`ps2xRuntime/src/lib/Kernel/EeScheduler.cpp:1552`) failed, and the debug CRT then called `abort()`. The last test that passed is "sceDmaReset re-enables DMAC DMAE" (`ps2xTest/src/ps2_memory_tests.cpp:1983`), so the test that aborted is most likely the next one, "sceDmaSend preserves guest-configured VIF1 TTE" (line 2015; **Unconfirmed**, it printed no line of its own before the abort). My reading: that test reaches scheduler code from a thread that is not the EE executor thread. The assert only exists in Debug builds (`assert` is compiled out with `NDEBUG`), so a Release run would go straight past it. Not chased. Tests after it did not run |
| Side effect (my mistake) | The debug CRT showed a modal "Debug Error! ... abort() has been called" dialog on LuciDin's screen. Future test runs must turn off CRT dialogs (a Release / RelWithDebInfo build, or `_set_abort_behavior(0, _WRITE_ABORT_MSG \| _CALL_REPORTFAULT)` plus `_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE)` in a wrapper, or `SetErrorMode`), and any hung test process is killed by PID |

A newer MSVC (VS 17.12 or later) may not hit the C1001 (**Unconfirmed**, not tried: it would mean updating
Visual Studio, LuciDin's call).

## 3. Results on SLUS_200.15

Input: a read-only copy of `disc/extract/SLUS_200.15` (SHA-1 6087A8CA..., same as `docs/toolchain.md`). The ELF
is stripped, so PS2Recomp's paths are its own JAL-scan heuristic or a "Ghidra map" CSV. Instead of Ghidra I fed
it **our split's function list** (`tools/recomp/syms_to_csv.py` reads the FUNC symbols of
`build/SLUS_200.15.syms.elf` from ER-003 and writes `name,start,end,size`). Configs: `tools/recomp/make_configs.py`.

### 3.1 Analyzer (`ps2_analyzer`, embedded SCE symbol database)

| Measure | Value |
|---|---|
| Run time | under 1 s |
| Functions found (JAL scan) | **2,991** (our split: **3,606**) |
| SCE SDK symbol matches from its embedded database | 502 |
| `stubs` written (SDK functions with a runtime handler, bound `name@address`) | 250; by family: sceCd 35, sceSif 28, scePad 24, sceMc 18, sceGs 15, sceDma 13, sceMpeg 12, sceIpu 4, sceTty 4, sceSd 3, newlib/libc and others the rest |
| `entry_points` (SDK-like functions without a runtime handler) | 252 (for example `kprintf`, `VSync`, `sbrk`, `sceDevVu0*`, SIF RPC internals) |
| Patches, jump tables detected | 0, 0 |

The database names are its reading, not ours (**Unconfirmed** per name). One cross-check agrees with ER-004:
`sceGsResetGraph@0x001CE130` is exactly where `docs/census.md` starts libgraph.

### 3.2 Recompiler (`ps2_recomp`)

| Measure | Heuristic boundaries | Our split's boundaries |
|---|---|---|
| Functions | 2,991 | **3,606** (all of them) |
| Recompiled / stubbed (HLE) | 2,836 / 155 | **3,359 / 247** |
| Decode failures | 0 | **0** |
| **Unhandled instructions** | **0** | **0** |
| Errors / warnings | 0 / 324 | 0 / 304 |
| Warnings are | "unresolved JR/JALR", handled by promoting fallback entry points (36,948) | same (33,236 fallback entries in 304 functions) |
| Extra resumable entry points | 32,096 | 30,162 |
| `TODO_NAMED` (skipped) wrappers | 0 | 0 |
| `// Unimplemented` COP0 / FCR / VU control register reads or writes in the output | 0 | 0 |
| `SYSCALL` sites routed to `runtime->handleSyscall` | 136 | 140 |
| Output | 3,000 files, 54.6 MB, 1,219,771 lines of C++ | 3,610 files, 54.6 MB, 1,220,633 lines of C++ |
| Run time | about 2 s (4 output workers) | about 2 s |

Why the heuristic run stubs only 155 of the 250 configured stubs is not checked (**Unconfirmed**; probably its
function starts do not line up with all the bound addresses).

So the instruction set this game uses (ER-002 counted 2,222 VU0 macro ops, 330 MMI ops, 408 `lq`/`sq`, COP1
throughout) is all accepted: no instruction is rejected or stubbed. **Accepted is not the same as correct**:
`docs/research.md` §3 lists open upstream bugs in PROT3W, PSLLH/PSRLH/PSRAH, PADDUH/PSUBUH, PABSW/PABSH,
BC0T/BC0TL and VU0 R-register ops. Whether this game uses any of them was not counted. *(ER-020 counted it: see
`docs/recomp_opcodes.md`.)*

What the C++ looks like: one statement per guest instruction, with the address and disassembly as a comment,
for example `vmulax.xyzw` becomes `PS2_VMUL` on `__m128` with `_mm_blendv_ps` masking. Guest floats follow PS2
rules in `ps2_runtime_macros.h` (no Inf / NaN / denormal, saturate to 0x7FFFFFFF, x/0), checked upstream against
ps2autotests. Gaps seen in passing: denormal operands are left to the host (stated in the header);
`PS2_VDIV` and `PS2_VMULQ` are plain SSE without the PS2 range handling; the PS2's round-toward-zero is not
mentioned (**Unconfirmed** whether it is modelled); and the Release build flags of the runtime use `/fp:fast`
and `/arch:AVX2`, which can change float results (**Unconfirmed** in practice; the spike game build was
RelWithDebInfo, without them). For an as-shipped port these are the first things to test.

### 3.3 Does the C++ compile?

**Yes, cleanly.** The 3,610 generated files go in `ps2xRuntime/src/runner` and `include` of the
`game_build` clone (that is the upstream way); `tools/recomp/build_game.bat` builds `ps2EntryRunner` in
RelWithDebInfo (no link-time code generation, to avoid the C1001 above) with `-j 4`, reusing the raylib / imgui
sources already fetched. Result: 231 steps (unity build, batches of 32), **0 errors, 0 warnings, 237 s**,
`ps2EntryRunner.exe` 36 MB. A Release (LTCG) build of the game was not tried.

### 3.4 Boot try (LuciDin's yes, 17/18 Nov 2026)

One 60-second run, window moved to the secondary monitor and audio never initialised (two local lines in the
`game_build` clone: `SetWindowPosition(2020, 100)`, `InitAudioDevice()` commented out). Disc files copied to
`C:\rs\recomp\boot` (all but `DUMMY.OUT`; the runtime writes `mc0`, `mc1`, `imgui.ini` and a log next to the
ELF, so it must not run in `disc/extract`). Killed by PID after 60 s; it was still running (63 s CPU, 215 MB).

What happened, from the runtime's own logs:

1. ELF loaded (one segment 0x100000-0x1B7BAA0), entry 0x100008, heap set up at 0x1B7BAA0.
2. `sceSifInitRpc`, then **9 IRX modules loaded and started in PS2Recomp's IOP interpreter** from
   `cdrom0:\IOP\`: SIO2MAN, PADMAN, MCMAN, MCSERV, LIBSD, MODMIDI, MODHSYN, SDRDRV ("sdr driver version 1.4.0"),
   FSIOPSND. 45 SIF DMA transfers to the IOP followed (sound data, **Unconfirmed**).
3. `sceCdSearchFile("\ERDATA.BIN;1")` found it (LSN 0x100000, size 0x19CC8000).
4. Memory cards probed on both ports (`GetDir '/BISLUS-20015??'`), empty cards reported.
5. GS set up through GIF packets (display buffers, registers 0x41/0x42, 0x50-0x53 image transfers).
6. An MPEG (PSS) stream started: 4 `MPEG:DemuxPssRing` calls (64 KiB each) fed 32 video elementary-stream
   packets, the first starting with a sequence header (`000001B3`). The host decoder produced frames (its own
   count reached 3; the demux counter says `decoded=9`), then the ring stopped with "BACKPRESSURE decoded=9
   avail=327680" repeated: decoded pictures were not taken off the queue, so the stream stopped advancing (my
   reading of the log, **Unconfirmed**). Which `.PSS` file it was is not in the log (the first one on the disc in boot order is presumably
   AGETEC.PSS: **Unconfirmed**).
7. From then on the EE sat in a loop: PC 0x1C529C, one thread, about 1.8 million passes through the same 8
   functions (`func_001C5188` ... `func_001C8980`, which are in ER-004's game region, plus `func_001D0010` in
   libkernl). In 60 s only **141 of the 3,606 functions ran**. No picture was checked (no screenshot taken).

**Second run (Wed 18 Nov 2026, 00:53-00:54 Eastern, LuciDin's "run it again" through the dispatcher).** Same
setup, rebuilt with `PS2X_ENABLE_AGRESSIVE_LOGS=OFF` (no trace file was written; the console log now ends after the
SIF module loads, so it no longer shows the MPEG lines). Child-process error dialogs were off (`SetErrorMode`).
Window screenshots every 10 s (`C:\rs\recomp\shots\boot2_10s.png` ... `boot2_60s.png`, outside git). **From
10 s to 60 s the screen is one solid magenta frame** (the PS2 picture area, black bars at the sides) with the
runtime's own "Runtime Debugger" panel over it showing `PC 0x001C529C RA 0x001C529C SP 0x01EFFA90 GP 0x00360B70`.
That is the same stall as run 1. LuciDin confirmed from his monitor: "It's just this". So no movie frame and no
game picture ever reaches the screen. What the magenta means (for example the runtime's fill colour for a frame
it has not been given) is **Unconfirmed**. The window opened maximised on the secondary monitor, not at the
position the local patch asked for (not looked into).

**Not chased** (project rule: ask LuciDin first). Question for LuciDin: on a real PS2, what does the game show
first after the PS2 logo (the Agetec movie, a FromSoftware logo, a warning screen)? That tells whether step 6
is the expected first movie and the stall is the MPEG / IPU path. *Answered and chased by ER-018: see section 8.*

### 3.5 What the runtime still lacks (for this game), as far as the spike saw

| Area | State |
|---|---|
| SCE library HLE | 543 named stub handlers and 121 syscall handlers in `ps2_call_list.h`; the analyzer bound 250 of the game's SDK functions to them, 252 more have no handler. Families present: CD, SIF / RPC, pad, memory card, GS, DMA, MPEG, IPU, TTY, libsd, file I/O, VU0, font, Deci2 |
| MPEG / IPU (movies) | **The first blocker seen**: frames decode, then the PSS ring stalls on backpressure (3.4 step 6) |
| GS | CPU rasteriser backend (`gs_cpu_backend.cpp`); upstream open issues on fill rule, sub-pixel offsets, COLCLAMP, bilinear (`docs/research.md` §3). Not exercised beyond setup |
| VU1 | interpreter (`src/lib/vu/ps2_vu1_*.cpp`) and a VIF1 interpreter; README: "performance is very bad". The game's 4 VU microprograms (`.DVP.overlay`, ER-002) not exercised |
| IOP / SIF | works for this game's 9 modules at boot (real IRX code in the interpreter); `IOPRP165.IMG` not loaded or needed so far |
| Sound | SPU2 / libsd path not tried (run was muted) |
| Pad, memory card | pad not tried; memory card probe answers |

## 4. Gaps and risks

1. **Correctness, not coverage, is the open question.** No instruction is refused, but MMI and VU0 have known
   upstream bugs (3.2), and the float model has holes (denormal operands, VDIV / VMULQ, rounding mode,
   `/fp:fast` in Release). For our "as shipped first" rule, every opcode family the game uses needs tests
   against hardware or PCSX2 results.
2. **HLE replaces SDK code.** With the analyzer's config, 247 SDK functions are not run as recompiled code but
   swapped for runtime handlers. That is the fast route to a boot; the as-shipped route would instead recompile
   the SDK code too and emulate the hardware it touches. Both are possible with the same tool (just drop entries
   from `stubs`).
3. **Build quirks**: MSVC 14.41 C1001 on one test file; the debug-build assertion in the scheduler; the
   aggressive runtime logs (`PS2X_ENABLE_AGRESSIVE_LOGS` ON by default) wrote a **1.09 GB** trace in 60 s (the file
   was deleted; turn the option off for real runs).
4. **GPL-3.0.** A port linked with `ps2xRuntime` is GPL-3.0. Our decomp code is ours; a port repository that
   includes PS2Recomp has to be GPL. LuciDin to decide before any port code is published.
5. **Project health**: last commit 23 Oct 2026, 173 open PRs (`docs/research.md`). If upstream stalls, we carry
   our own fixes anyway.
6. **Function boundaries**: our split's 3,606 functions give a full, exact boundary set without Ghidra, and
   the census (ER-004) gives the SDK regions; both already line up with PS2Recomp's input format.

## 5. Recommendation

**Build on PS2Recomp; keep a fork for our fixes; do not write our own recompiler now.** (A judgement:
**Unconfirmed** until the boot is taken further.)

Reasons:

- It already accepts 100% of the game's instructions and functions, compiles cleanly on this machine with the
  tools already installed, and boots through IOP module loading, CD file lookup, memory card probe and GS setup
  in a first, untuned try. Writing our own recompiler to reach that point would take weeks, and would still
  need the same runtime (IOP interpreter, GS, VU1, HLE), which is most of PS2Recomp's value.
- Our split gives it exact function boundaries, and our decomp's matched C can later replace generated functions
  one by one (the hybrid build of the roadmap), since generated functions are per-address files.
- A fork (on LuciDin's GitHub, nothing pushed without his yes) is needed anyway: for our per-game override
  module, the as-shipped options (no `/fp:fast`, recompiled SDK instead of HLE where it matters), and fixes we
  find. Upstream fixes can be merged in; ours can be offered back.
- Reasons it could change: if the MPEG / GS / VU1 paths turn out to need deep rework for this game, or if the
  GPL is unacceptable for the port, the recompiler core (about 12k lines in `ps2xRecomp/src/lib`) is small
  enough to replace later while keeping the same output layout.

## 6. Reproducing it

```
rem 1. clone (source only; deps come from FetchContent)
git clone https://github.com/ran-j/PS2Recomp C:\rs\recomp\PS2Recomp
rem 2. build tools (MSVC 2022 + bundled CMake/Ninja, -j 4)
cmd.exe /c C:\rs\recomp\build_ps2recomp.bat          (copy of tools\recomp\build_ps2recomp.bat)
rem 3. function map from our split (needs make build/SLUS_200.15.syms.elf in ..\Decomp); since ER-110, from the
rem    port repository's root:
..\Decomp\.venv\Scripts\python.exe -I tools\recomp\syms_to_csv.py ..\Decomp\build\SLUS_200.15.syms.elf C:\rs\recomp\work\split_functions.csv
rem 4. analyzer on a read-only copy of the ELF, then the two configs
ps2_analyzer.exe C:\rs\recomp\work\SLUS_200.15 C:\rs\recomp\work\analyzer_stripped.toml
python -I tools\recomp\make_configs.py C:\rs\recomp\work\analyzer_stripped.toml C:\rs\recomp\work C:/rs/recomp/work/split_functions.csv
rem 5. recompile
ps2_recomp.exe C:/rs/recomp/work/cfg_split.toml
rem 6. copy out_split\*.cpp to game_build\ps2xRuntime\src\runner, *.h to ...\include, then
cmd.exe /c C:\rs\recomp\build_game.bat               (copy of tools\recomp\build_game.bat)
rem 7. run (only with LuciDin's yes): ps2EntryRunner.exe C:\rs\recomp\boot\SLUS_200.15
```

## 7. Not verified

- Whether the generated code is *correct* for any function (no differential test was run).
- Which PSS was playing at the stall, and whether the screen showed anything (no screenshot).
- A Release / LTCG build of the game; the unit tests past the debug assertion.
- Whether a newer MSVC avoids the C1001.
- Whether Eternal Ring uses any of the MMI / VU0 opcodes with open upstream bugs. *Answered by ER-020 (19 Nov 2026):
  `docs/recomp_opcodes.md` (yes: `sqrt.s` and `cvt.w.s` are wrong at every site; VU0 FDIV / VFTOI edge cases; vf0
  not pinned in thread contexts; 128-bit alignment; the MMI the game uses is right by reading).*
- The analyzer's 502 SDK names, apart from the libgraph start.
- Why the heuristic run stubbed 155 functions, not 250.

## 8. ER-018: the first movie (Wed 18 Nov 2026)

Written by ER-018 (Opus 5.5, high), work 15:51 to about 16:40 Eastern. Question: why does the recompiled build stall
in the first movie (section 3.4), and can it get past it? **Short answer: the stall had three causes, all in
PS2Recomp's runtime, all fixed locally; the movie now plays to its end-of-movie wait, but (a) far too slowly and
(b) without a visible picture.** So the boot is **not** past the first movie yet; the two remaining causes are
written down in 8.5 for the next card.

Nothing here is in git except this text and `tools/recomp/ER-018_runtime_patches.md` (a description in our own
words). The patches, logs, screenshots and the PCSX2 captures stay in `C:\rs\recomp\` and `C:\rs\captures\er018\`.

### 8.1 Reference: what the real game does (PCSX2 2.5.185, real BIOS, LuciDin's yes)

One muted run of the US ISO, fast boot, PCSX2 window on the secondary monitor (LuciDin's saved layout). Instead of
driving the debugger GUI, the game's own variables were read over PCSX2's PINE socket (read-only, every 0.25 s;
`C:\rs\captures\er018\pine_probe.py`, log `pine_log.csv`). PINE and volume 0 were set in `PCSX2.ini` for the run
only; the file was backed up and restored byte-identical afterwards (checked with `diff`). Addresses and what they
hold come from the game code read in 8.2.

| Reading | Agetec movie (from about 10.6 s after launch) | Second run of the same player (from about 23.5 s) |
|---|---|---|
| CreateThread result for the decoder thread (`0x35C3C8`, priority 0) | **3** (valid id) | 5 |
| CreateThread result for the idle thread (`0x35C3CC`, priority 0) | **2** (valid id) | 4 |
| Picture size (`sceMpeg` at `0x34D068`) | 640 x 448 | 640 x 448 |
| Pictures decoded (`0x34D070`) | rises steadily to 206 (0xCE) at 17.4 s, so about 30 pictures a second for about 7 s | rising at the same rate when the run stopped |
| Display queue (`0x34D014`, 5 slots) | 4 to 5 all the time | 4 to 5 |
| VBlank handler "playing" flag / counter (`0x35C3E4` / `0x35C3E8`) | 1 / rises by about 60 a second | same |
| Screenshot | Agetec logo (red and white on black) | the opening FMV (lake and pier), so this is `EROPEN.PSS` (Unconfirmed by a file log) |

Between the two runs (17.9 s to 23.5 s) the player is idle (flag 0, thread ids unchanged), so the FromSoftware logo
is **not** drawn by this movie player (where it comes from: not checked). The first stream's packet layout matches
`AGETEC.PSS` (first private-stream-1 audio packet at file offset 0x1700E, which fits the callback counts in the
recomp log), but no log names the file: **Unconfirmed**.

### 8.2 How the game's movie player works (read from our split's asm)

The player is game code in `text_00150878` and has the same shape as the SDK's PSS sample player (my reading:
**Unconfirmed**; all role names below are **Unofficial**):

| Address | Role |
|---|---|
| `func_001C53D8` | setup: display env (`func_001C5F40`: `sceGsResetGraph(0,1,2,1)`, `sceGsSetDefDispEnv`, `sceGsPutDispEnv`), videoDec create (`func_001C87E0`: `sceMpegCreate` and six `sceMpegAddCallback`s, types 0 to 5), audio buffer (`func_001C57C0`: 0xC000 bytes on the EE, a 0x6000-byte IOP buffer, preset size 0x6000), two `sceMpegAddStrCallback`s (video `func_001C6FE0`, type 0; audio `func_001C7108`, type 2), two threads at **priority 0** (idle `func_001C5798`, decoder `func_001C8B48`), CD stream open, VBlank-start handler `func_001C6E30` (INTC 2) and GIF-DMA-end handler `func_001C6F50` (DMAC 2) |
| `func_001C5188` | main loop: CD stream to ring, `RotateThreadReadyQueue(0)` (`func_001C53D0`, syscall 0x2B; the stall PC 0x001C529C is its return address), `sceMpegDemuxPssRing`; display start gate at 0x001C52E8: audio preset (`func_001C5A48`: sent-to-IOP count `+0x50` >= `+0x48`) **and** display queue full (`func_001C8660`), then `func_001C6F90(1)` sets the playing flag; afterwards waits for the decoder to finish (0x001C5340-0x001C5388) |
| `func_001C8B48` / `func_001C8BB8` | decoder thread: wait for a free display slot (`func_001C8700`, yielding), `sceMpegGetPicture(mpeg, slot, 0x460)`, mark the slot full, yield; until `sceMpegIsEnd` |
| `func_001C6E30` | VBlank handler: if playing and `sceGsSyncPath(1,0)` reports idle, takes the oldest full slot and, by GS field (CSR bit 13), sends one of its two pre-built half-picture DMA packets (`func_001C6E00`), switching DISPFB with `func_001C64F8` (`sceGsPutDispEnv`) |
| `func_001C6160` | builds each slot's GIF packet: 40 x 28 IMAGE transfers of 16 x 16 RGBA32 macroblocks (column by column, 1 KiB each) to a texture at TBP 4480, then sprites into the frame buffer |
| `func_001C8CA8`, `func_001C8D30` | libmpeg **Nodata** (type 1) and **Background** (type 4) callbacks; **both call `func_001C5B38`, the only code that sends movie audio to the IOP** (SIF DMA) and raises the preset count |

### 8.3 The three faults in PS2Recomp (e563698) and the fixes

1. **Priority-0 threads were refused.** `EeScheduler::createThread` accepted priorities 1 to 127 only and returned
   KE_ILLEGAL_PRIORITY (-403) for 0, although the runtime itself runs the main thread at 0. The game creates its
   decoder and idle threads at 0, so neither existed (`activeThreads=1` in run 1) and nobody called
   `sceMpegGetPicture`; the demux filled its picture queue and then refused input ("BACKPRESSURE"). The real BIOS
   accepts 0 (8.1: ids 3 and 2). **Fix:** accept 0 to 127. After it: `activeThreads=3` (as on PCSX2) and the decoder
   ran, but stopped after 5 pictures (the 5 display slots were never emptied).
2. **libmpeg callbacks registered with `sceMpegAddCallback` were stored but never called.** The display never
   started because its gate waits for movie audio to be preset on the IOP, and the game sends that audio only from
   its Nodata and Background callbacks, which real libmpeg calls from inside `sceMpegGetPicture`. In the verbose
   trace, `func_001C5A48` ran 362,445 times and never passed; `func_001C5B38` ran 0 times. **Fix:** the HLE
   `sceMpegGetPicture` now calls every registered Background (type 4) callback once per call, on the calling
   thread, before the picture step (Nodata is not called: it refills the guest IPU path, which the HLE does not
   use). After it: audio was sent (`func_001C5B38` 7 calls in a short verbose run), the display started
   (`func_001C6F90`), the VBlank handler sent pictures and the GIF handler freed slots; the main thread reached the
   end-of-movie wait (PC 0x001C5368). The screen was still magenta.
3. **PMODE stayed 0, so no frame was ever presented** (the magenta is the host window's own fill colour when the GS
   backend returns no frame: `GenImageColor(..., MAGENTA)` in `ps2_runtime.cpp`). The HLE `sceGsSetDefDispEnv` wrote
   only DISPFB and DISPLAY into the game's env struct and left PMODE, SMODE2 and BGCOLOR as the game's zeroed
   memory, and the HLE `sceGsPutDispEnv` copies the struct into the registers, so both display circuits were off.
   **Fix:** the HLE `sceGsSetDefDispEnv` now computes what the shipped libgraph code at 0x001CE2E8 computes: PMODE
   0x66, SMODE2 from the GS params (non-interlaced 2; interlaced 3 in field mode, 1 in frame mode), DISPFB from psm
   and width, DISPLAY with the NTSC (DX 0x27C; DY +0x32 interlaced, +0x19 not) or PAL (0x290; +0x48 / +0x24) origin,
   MAGH = (2559 + w) / w - 1 and DH doubled in interlaced field mode, BGCOLOR 0; dx / dy are read from $t0 / $t1
   (EABI) instead of the runtime's register-or-stack guess. After it: PMODE 0x66, SMODE2 3, DISPLAY
   0x1BF9FF0183227C (DX 0x27C, DY 0x32, MAGH 3, DW 2559, DH 447), a frame is presented each time, and the magenta
   is gone.

### 8.4 Boot runs (muted, secondary monitor, killed by PID; LuciDin's yes)

| Run | Build | Result |
|---|---|---|
| 3 (60 s) | fix 1 | still magenta; a second thread (the idle thread) is now seen running |
| 4 (verbose, 24 s) | fix 1 | `activeThreads=3`; 5 pictures served, then the decoder waits for a display slot; the VBlank handler returns at once |
| 5 (60 s) | fixes 1, 2 | magenta; at 60 s the main thread is at the end-of-movie wait 0x001C5368 |
| 6 (verbose, 24 s) | fixes 1, 2 | display path runs; DISPFB1 switches to FBP 0x46 |
| 7, 8 (24 s, 30 s) | + a temporary latch log | PMODE 0 and SMODE2 0 at every presentation |
| 9, 10 (60 s, 40 s) | fixes 1-3 (+ debugger panel hidden at start) | black screen with some static garbage tiles that move with the field; no logo (screenshots every 2 s for 40 s) |
| 11 (verbose, 40 s) | fixes 1-3 | per picture: one 1,218,752-byte GIF packet, then textured sprites (TBP 4480, FST) into FBP 0 / 0x46 |
| 12 (150 s, temporary PC log) | fixes 1-3 | main thread at the end-of-movie wait from about 65 s to 150 s, the decoder still feeding the display; guest VBlank count only 928 after 150 s |
| 13 (30 s) | final build (fixes 1-3, no diagnostics) | same picture as run 10 |

### 8.5 What still blocks the first movie (for the next card)

1. **Guest VBlank runs at about 5 to 9 per second, not 60.** *(Fixed by ER-029: section 9.)* `EeScheduler` raises VBlank only when both 16.7 ms of
   host time **and** about 4.9 million EE cycles have passed. The movie threads spend their time in
   `RotateThreadReadyQueue` loops, which add few guest cycles per host second, so VBlank falls behind (run 12:
   vsync 469 at 75 s, 928 at 150 s; about 500 presentation latches in 60 s in run 9). The movie advances one
   picture per two VBlanks, so it plays 7 to 12 times too slowly and had not finished after 150 s. Likely
   direction: charge realistic cycle costs for syscalls and thread switches, or let VBlank follow host time when
   every thread is only yielding (to be compared with how PCSX2 counts them). Not tried.
2. **The movie picture is not visible.** The decoded pictures are real (FFmpeg, 640 x 448), they are written in the
   macroblock column order the game's packets expect (checked against `func_001C6160`), the packets reach the GS
   and frames are presented, yet the screen shows black plus static tiles. Not yet known whether the IMAGE
   transfers land at TBP 4480 in the CPU GS backend, or whether the sprite sampling is wrong. Next step: dump GS
   memory at TBP 4480 after one upload and compare it with the HLE frame.

Other HLE gaps seen on the way (not needed for this movie, not changed): the HLE `sceGsResetGraph` sends PMODE and
SMODE2 as A+D writes to 0x41 / 0x42, which the GS front end treats as SCISSOR_2 / ALPHA_1, so they never reach the
privileged registers (only its 0x59-0x5F writes do); `ChangeThreadPriority` still refuses priority 0;
`RotateThreadReadyQueue(0)` is read as "the caller's priority" (same result here, since the caller runs at 0);
`sceMpegGetPictureRAW8` is a TODO; the libmpeg Nodata callback is never called.

### 8.6 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er018_movie_boot.patch` | the three fixes as a diff against e563698 (`EeScheduler.cpp`, `Stubs/MPEG.cpp`, `Stubs/GS.cpp`); SHA-1 929e44d0... |
| `C:\rs\recomp\patches\er008_er018_local_run_tweaks.patch` | run conveniences, not fixes: ER-008's window position and no audio device, ER-018's debugger panel hidden at start (F1 shows it) |
| `C:\rs\recomp\game_build` | the patched clone; both builds (`out\game` normal, `out\game_logs` verbose) are built from it |
| `C:\rs\recomp\scripts\boot_run3.ps1` ... `boot_run13.ps1`, `C:\rs\recomp\build_game_logs.bat` | run and verbose-build scripts |
| `C:\rs\recomp\boot3_*.txt` ... `boot13_*.txt`, `C:\rs\recomp\shots\boot3_*.png` ... `boot13_*.png` | logs and screenshots (the verbose traces, 0.4-0.7 GB each, were deleted) |
| `C:\rs\captures\er018\` | PCSX2 PINE probe, run script, log and screenshots, `PCSX2.ini.bak` |

A description of the patches in our own words is in `tools/recomp/ER-018_runtime_patches.md`. Nothing is pushed
anywhere (the PS2Recomp fork waits on the GPL-3.0 decision, ER-019).

### 8.7 Not verified / Unconfirmed

- That the first stream is `AGETEC.PSS` and the second `EROPEN.PSS` (layout and screenshot match; no file log). *ER-043: the recomp now plays the second movie too, and it shows the opening FMV; file names still inferred.* *ER-046: confirmed by the code: `func_00101F20` plays `"AGETEC.PSS"`, then `"EROPEN.PSS"` (string literals at `0x00353FE0` / `0x00353FF0`).*
- The SDK-sample reading of the player and every Unofficial name in 8.2.
- That calling Background once per `sceMpegGetPicture` matches how often real libmpeg calls it (it is called while
  waiting on the IPU, so likely several times per picture); enough here, audio rate not measured.
- Movie audio: never heard (all runs muted; the IOP-side playback was not checked).
- The VBlank-pacing explanation in 8.5 item 1 is my reading of the scheduler code and the counts; no profile taken.
- Whether fix 3 is right for every game: it follows this game's libgraph 1.6x copy; other SDK versions may differ.
- The unit tests (`ps2x_tests`) were not run against the patched runtime.

## 9. ER-029: VBlank pacing (Thu 19 Nov 2026)

Written by ER-029 (Opus 5.5, high). Question: why does guest VBlank run at 5 to 9 Hz (8.5 item 1), and how should
the runtime pace it? **Short answer: the runtime's cycle counter is not a clock (it counts loop turns, not
instructions), and VBlank waited for it. With LuciDin's ruling, guest time now follows host time; VBlank runs at
59.94 Hz (measured) and the Agetec movie plays its 210 pictures in about 7 s, as on PCSX2. The boot still does not
leave the movie: the player never sees the end of the stream (9.5).** The change is a second local patch,
`C:\rs\recomp\patches\er029_vblank.patch`, on top of ER-018's (outside git; described in
`tools/recomp/ER-029_vblank_patch.md`).

### 9.1 Cause (read from the code)

- `EeScheduler` raises VBlankStart only when **both** its host deadline (16,667 us after the last one) **and** its
  cycle deadline (about 4.9 M EE cycles after the last one) have passed (`processDueDeadlines`).
- The EE cycle counter only moves at checkpoints: generated code charges a fixed **32 cycles per backward branch
  inside a function** (`eeCheckpointDue()`, emitted by `ps2xRecomp`'s `ControlFlowEmitter::emitInternalTarget`) and
  **8 cycles per transfer through the dispatcher** (`dispatchGuestBranch`, and each turn of `EeScheduler::run`).
  Straight-line code, direct calls and syscalls charge nothing, whatever their length. So the counter measures
  loop turns, not time.
- Eternal Ring's movie threads spend their time in `RotateThreadReadyQueue(0)` loops (8.2): each turn is a
  syscall, a thread switch and a dispatcher pass, which costs the host far more than the 8 to 40 cycles it is
  charged. The cycle deadline therefore arrives only 5 to 9 times per host second, and VBlank with it.
- The EE side also used the wrong rate: 16,667 us is 60.00 Hz, while the IOP side (`kVblankPeriodCycles` in
  `iop_emulator_const.h`) and the HLE CD stream clock (`Stubs/CD.cpp`) both use the NTSC field rate 60000/1001 Hz
  (59.94), so EE and IOP VBlanks drifted apart by 0.1%.

### 9.2 The model (LuciDin's ruling, 19 Nov 2026: "Both, staged")

Two options were put to LuciDin: (a) make guest time follow host time in the runtime; (b) make the recompiler
charge each block's real instruction count and keep the cycle gate. He chose both, staged: (a) now in ER-029,
(b) later as its own card, with host time kept as a floor.

What ER-029 does (all in `Kernel/EeScheduler.cpp` and `include/runtime/ee_scheduler.h`):

1. **Guest time = host time at the console clock.** The scheduler keeps a host anchor (the host instant of EE cycle
   0). Whenever events are processed, the EE cycle counter is pulled up to `(now - anchor) x 294,912,000`
   (`syncCycleToHostTime`). Cycle advances go through the existing `accountCycles`, so the **EE timers and the IOP
   also advance at the console rate** (the IOP runs `eeCycles / 8`).
2. **Host deadlines are derived from cycle deadlines** (`hostDeadlineForCycle` = anchor + cycle / 294.912 MHz), for
   VBlankStart, VBlankEnd, alarms and the idle wait on EE timers, so all events share one time base.
3. **VBlank at the NTSC field rate.** Field n starts at EE cycle `floor(n x 294,912,000 x 1001 / 60,000)`
   (4,920,115.2 cycles per field), computed from the field number each time, so no rounding accumulates; VBlankStart
   events carry their field number. VBlankEnd stays 500 us after VBlankStart (unchanged).
4. **Host time is polled at checkpoints.** Every 64 checkpoints, `checkpointDue` compares the host clock with the
   earliest host deadline and returns to the dispatcher if it has passed, so a deadline is noticed even inside
   generated code that charges few cycles.
5. **Unchanged:** if charged cycles run ahead of host time (fast loops), the guest still waits at the cycle deadline
   until the host deadline, so it never runs faster than the console.
6. **Long host stalls** (debugger, window drag, a long HLE call): the guest clock catches up by at most 250 ms
   (15 fields; **Unofficial** choice) and skips the rest of the stall, so a pause is not followed by a storm of
   VBlanks. Shorter stalls are caught up in full, as on a console whose game misses VBlanks while busy.

What the yield loops count as: nothing special. They charge what generated code charges; time passes by the host
clock while they spin, as it does on the console while its threads yield.

What matches the console and what does not:

| Behaviour | After ER-029 |
|---|---|
| VBlank count over time, VBlank-driven clocks, logic run once per VBlank, field parity (CSR bit 13) | at the console rate, 59.94 Hz (measured, 9.3) |
| EE timers, IOP progress (IOP VBlank waits, sound driver timing) | at the console rate in host time (by construction; not measured) |
| How many turns a busy-wait or polling loop makes per VBlank (and any RNG advanced in such loops) | **not** console-matched: depends on host speed. It did not match before either; matching needs real cycle costs from the recompiler (follow-up, 9.6) |
| A game frame that takes the host longer than a field | VBlanks still come on time and the game sees a missed VBlank, as an overloaded console would |

### 9.3 Measurement (run 1, Thu 19 Nov 2026, about 15:37 Eastern; 90 s, muted, killed by PID)

Build with a temporary diagnostic (removed before the final build) that printed, every 30 VBlanks, the VBlank count,
host seconds since the anchor, EE seconds (cycles / 294.912 MHz), and three game variables from 8.1: the playing flag
`0x35C3E4`, the handler's VBlank counter `0x35C3E8`, and `sceMpeg` frameCount `0x34D070`.

| Reading | Recomp after ER-029 | PCSX2 2.5.185 (ER-018's PINE log, 8.1) |
|---|---|---|
| VBlank rate | 5,310 VBlanks from 1.502 s to 90.090 s = **59.940 Hz**; EE time equals host time to within 1 ms throughout | handler counter about 60 a second |
| Movie start (playing flag 1) | about 1.33 s after launch (counter 10 at 1.502 s) | 10.89 s after launch (with BIOS and fast boot) |
| Pictures decoded | 9 at 1.5 s, 112 at 5.0 s, 197 at 8.0 s, **210** from 8.5 s on: about 7.0 s of decoding, one picture per two VBlanks | rises to 206 at 17.43 s, then the counter is reset; playback took 421 VBlanks (counter 0x1A5) = about 7.0 s, so about 210 pictures |
| After the last picture | playing flag stays 1, counter keeps rising, frameCount stays 210 until the run was killed at 90 s | videoDec state (`0x34D110`) goes 2 then 3, display queue empties, playing flag 0 at 17.94 s, then the FromSoftware logo |

Before ER-029 (8.4 run 12): 928 VBlanks in 150 s (6.2 Hz) and the movie unfinished after 150 s.

Run 2 (about 18:36 Eastern, 30 s): the final build, no diagnostics, runs the same way. The screen is black with
static tiles, as in ER-018. In run 1's 6 s screenshot a fragment of the **red Agetec logo** shows at the bottom edge
of the frame (`C:\rs\recomp\shots\er029_r1_06s.png`), which is a lead for ER-030 (a picture landing at the wrong
place). Run 2's window opened at x = 806, which may be the primary monitor (run 1: x = 2012); the window code was
not changed.

### 9.4 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er029_vblank.patch` | the change, as a diff against the ER-018 state of `ee_scheduler.h` and `EeScheduler.cpp` (237 lines; SHA-1 0bd1aee6...). Checked: applies on the ER-018 state to identical files and reverse-applies on `game_build` |
| `C:\rs\recomp\work\er029_base\` | the two files as they were after ER-018 (the patch base) |
| `C:\rs\recomp\scripts\er029_run1.ps1`, `er029_run2.ps1` | run scripts; logs `C:\rs\recomp\er029_r1_*.txt`, `er029_r2_*.txt`; screenshots `C:\rs\recomp\shots\er029_r1_*.png`, `er029_r2_*.png`; build logs `C:\rs\recomp\er029_build*.txt` |

### 9.5 What still blocks the first movie (not traced: LuciDin, "write it down only")

*Fixed by ER-043 (section 10). Correction: `func_001DBC40` returns `sys[1] == 0`, not the word itself.*

The main thread sits in the player's end-of-movie loop at 0x001C5368 (8.2): it loops until either
`func_001C8B00(videoDec)` is true (the CD ring holds no data, `func_001C89D8` / `func_001C8080`, **and**
`func_001DBC40(mpeg)` is non-zero) or `func_001C8980(videoDec)` (videoDec `+0xA8`, the state PCSX2 shows going to 3)
equals 3. A cheap read found that **`func_001DBC40` runs as recompiled guest code, not through the HLE
`sceMpegIsEnd`**: it returns the word at `*(mpeg + 0x40) + 4`, a field inside libmpeg's own state. The HLE MPEG path
replaced `sceMpegGetPicture` and friends, so most likely nothing ever writes that field (my reading,
**Unconfirmed**; that `func_001DBC40` is `sceMpegIsEnd` is also **Unconfirmed**, from its shape and its use). What
sets videoDec `+0xA8` to 2 and 3 was not looked up. Next step: find the writers of videoDec `+0xA8` and of the libmpeg
end field, and either bind `func_001DBC40` to the HLE `sceMpegIsEnd` or have the HLE write the field.

### 9.6 Follow-ups

1. The end of the first movie (9.5).
2. Stage 2 of LuciDin's ruling: per-block cycle costs from the recompiler (instruction count per block, charged at
   block exits), with host time kept as the floor. Touches `ps2xRecomp` (`control_flow_emitter.cpp`) and needs a
   full regenerate.
3. Unit tests (`ps2x_tests`) against the patched runtime: not run by ER-018 or ER-029 (no test in `ps2xTest` names
   the VBlank period, but scheduler tests may rely on the old cadence).

### 9.7 Not verified / Unconfirmed

- The PCSX2 side was not run again: the comparison uses ER-018's PINE log (8.1). That PCSX2 also counted 210
  pictures is inferred from its 421 VBlanks of playback (frameCount was last sampled at 206).
- That EE timers and the IOP now run at the console rate (by construction; not measured). The IOP now runs about
  36.9 M cycles per host second, far more than before; no slowdown was seen in the movie, but sound was never heard
  (all runs muted).
- VBlankEnd 500 us after VBlankStart (EE) against the IOP's period / 16 (about 1.04 ms): both unchanged; the real
  NTSC VBlank length was not checked.
- The alarm tick stays 64 us; one NTSC line is about 63.56 us (from the NTSC line rate; **Unconfirmed** for the
  PS2's SetAlarm unit). Whether Eternal Ring uses SetAlarm was not checked.
- The non-interlaced NTSC rate and PAL are not handled (the game runs interlaced NTSC: SMODE2 3, 8.3); some
  emulators use a slightly different rate for non-interlaced NTSC (**Unconfirmed**).
- The 250 ms catch-up cap and the 64-checkpoint poll interval are **Unofficial** choices.

## 10. ER-043: the end of the first movie (Thu 19 Nov 2026)

Written by ER-043 (Opus 5.5, high), work 18:49 to 19:12 Eastern. Question: why does the player wait forever at
its end-of-movie check 0x001C5368 (9.5)? **Short answer: two gaps between the game's libmpeg calls and the HLE MPEG
path, both fixed. The Agetec movie now ends as on PCSX2, the player shuts down, the screen stays black for about
4.5 s (where PCSX2 shows the FromSoftware logo; nothing is visible here) and the opening FMV starts: LuciDin saw the
lake picture in run 2.** The fix is two libmpeg bindings in our `tools/recomp/make_configs.py` and a third local
patch, `C:\rs\recomp\patches\er043_mpeg_isend.patch` (described in `tools/recomp/ER-043_mpeg_end_patch.md`).

### 10.1 How the player ends a movie (read from our split's asm; role names Unofficial)

| Address | What it does |
|---|---|
| `func_001C5188` main loop | `a3` is the stream size in bytes. It reads the file with `sceRead` (`0x001D2F30`, HLE) 64 KiB at a time into the ring and demuxes with `sceMpegDemuxPssRing`, counting the bytes down; when fewer than 5 remain it calls `func_001C8A30` until it succeeds, then waits in the end loop at 0x001C5368 |
| `func_001C8A30` | writes the 4 bytes at `D_0035C400` (`00 00 01 B7`, the MPEG sequence end code; read from the ELF) into the video bitstream buffer and sets the videoDec state (`+0xA8`, 0x0034D110) from 0 to **2** (input finished) |
| end loop 0x001C5368 | leaves when `func_001C8B00(videoDec)` is true (ring empty, `func_001C89D8`, **and** `func_001DBC40(mp)`) or the state is **3** |
| `func_001C8BB8` decoder thread | loops `while (!func_001DBC30(mp) && state != 1)`: wait for a free display slot, `sceMpegGetPicture`, mark the slot full, yield; then `sceMpegReset`; `func_001C8B48` waits until the display queue (`0x0034D014`) is empty and sets the state to **3** |
| `func_001DBC30` | `return mp->sys[0]`: **sceMpegIsEnd** (our reading, Unconfirmed) |
| `func_001DBC40` | `return mp->sys[1] == 0` (`sltiu 1`; 9.5 said "returns the word", which was wrong): **sceMpegIsRefBuffEmpty** (Unconfirmed) |
| `func_001DBAD8` | `return 1`: likely sceMpegDelete (Unconfirmed); not on the path |

So the 2-then-3 that PCSX2 shows (9.3) is "input finished" then "decoder done and display drained". The order of the
libmpeg functions (GetDecodeMode, IsEnd, IsRefBuffEmpty, Reset, ClearRefBuff) and the player's shape fit the SDK's
PSS sample player (Unconfirmed, as in 8.2).

### 10.2 The two causes

1. **IsEnd and IsRefBuffEmpty ran as guest code.** The analyzer's symbol database does not name `0x001DBC30` and
   `0x001DBC40` (a few instructions each), so `ps2_recomp` recompiled them; they read `*(mp+0x40)` words 0 and 1,
   libmpeg's private state, which the HLE `sceMpegGetPicture` never writes (run 1 log: both stay 0 for the whole
   run). The decoder thread's loop could therefore never end. The runtime already has HLE `sceMpegIsEnd` and
   `sceMpegIsRefBuffEmpty`; our `make_configs.py` now adds both bindings to the `stubs` list. Regenerating changes
   exactly three files (checked by comparing all 3,610 generated files with the ER-008 output).
2. **The HLE never learned that the input had ended.** HLE `sceMpegIsEnd` needs a "producer EOF", which only the
   `sceCdSt*` stubs raise. Eternal Ring never calls `sceCdSt*` (no reference from game code or data: only libcdvd's
   own files name them); it reads with `sceRead`. Run 1 with the bindings: `streamEnded=1` (the PSS's own program
   end code was demuxed), no decoded picture left, presentation complete, but `producerEof=0`, so IsEnd stayed 0;
   the decoder thread kept calling `sceMpegGetPicture`, which returns at once with no picture once the stream has
   ended, and kept re-queuing old slots (display queue 5 for ever, playing flag 1). **Fix** (`MPEG.cpp`): the gate
   also passes when no `sceCdSt` stream was ever started (`cdStreamGeneration` 0, globally and for this playback)
   and `streamEnded` is set. Games that stream with `sceCdSt` keep the old rule.

The game's own `00 00 01 B7` goes into the guest video bitstream buffer, which the HLE decoder does not read (it
decodes from the demuxed PSS), so the HLE cannot see it; the PSS's program end code arrives at the same point (the
whole file demuxed), so it serves as the end of input.

### 10.3 Runs (Thu 19 Nov 2026, muted, window on the secondary monitor, killed by PID; LuciDin's yes)

| Run | Build | Result |
|---|---|---|
| 1 (19:02, 40 s) | bindings + temporary state log | IsEnd now HLE; `producerEof=0` from VBlank 487 on; state 2, display queue 5, playing flag 1 until killed |
| 2 (19:05, 17 s: a pipeline mistake in my run command ended the script early; then one screenshot and a kill by PID) | both fixes + temporary state log | see 10.4; LuciDin, watching: the opening FMV (lake, mountains, forest) in the bottom half of the window, garbage in the top half |
| 3 (19:06, 24 s, a screenshot each second) | final build, no diagnostics | Agetec movie (static tiles, a red Agetec logo fragment at the bottom edge at 7 s), **black from 9 s to 13 s**, opening FMV from about 14 s (bottom half correct at 15 s) |

The window opened at x = 2012 (the secondary monitor, `DISPLAY1` at x 1920 to 3839) in all three runs; the run
script (`C:\rs\recomp\scripts\er043_run.ps1`) now moves it there if it ever opens on the primary monitor (not needed
this time). ER-029's x = 806 was not reproduced.

### 10.4 Measurement (run 2 state log, every 30 VBlanks, plus IsEnd changes)

| Reading | Recomp after ER-043 | PCSX2 2.5.185 (ER-018's PINE log, 8.1 / 9.3) |
|---|---|---|
| Pictures | 210 served; the last one at about VBlank 487 | about 210 (421 VBlanks of playback) |
| State | 0, then **2** by VBlank 480 (input finished), **3** by VBlank 510 | 2 then 3 |
| End | IsEnd 1 at VBlank 489; by VBlank 510 display queue 0, playing flag 0, frameCount reset to 0 (`sceMpegReset`) | queue empties, playing flag 0 at 17.94 s, counter reset |
| Gap before the next player run | player idle from about VBlank 500 to 774, about 4.5 s | 17.9 s to 23.5 s, about 5.6 s, showing the FromSoftware logo |
| Next player run | starts at VBlank 774 and decodes at the same rate (122 pictures by VBlank 1020); the picture is the opening FMV | `EROPEN.PSS` (8.1) |

The second movie being the opening FMV is now seen in the recomp too (LuciDin, run 2); the file name `EROPEN.PSS`
is still an inference (no file log). Why the gap is about 1 s shorter than on PCSX2: not checked (Unconfirmed
reading: PCSX2 reads at disc speed, while the HLE file reads take no guest time).

### 10.5 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er043_mpeg_isend.patch` | the `MPEG.cpp` change as a diff against its ER-018 state (SHA-1 1d73ebcb...); checked: applies there to a file identical to `game_build`'s, reverse-applies on `game_build` |
| `C:\rs\recomp\work_er043\` | configs and generated output with the two bindings (`out_split`), the three replaced generated files as they were (`pre_er043\`), `MPEG.cpp` before ER-043 (`pre_diag\`) |
| `C:\rs\recomp\scripts\er043_run.ps1` | run script (a screenshot every `-Step` s, window placement check); logs `C:\rs\recomp\er043_r1_*.txt` to `er043_r3_*.txt`; screenshots `C:\rs\recomp\shots\er043_r*`, contact sheet `er043_r3_sheet_07-15.png`; build logs `C:\rs\recomp\er043_build*.txt` |

`EeScheduler.cpp` / `ee_scheduler.h` were checked identical to the ER-029 patch result after the temporary
diagnostic was removed.

### 10.6 Not verified / Unconfirmed

- The names sceMpegIsEnd / sceMpegIsRefBuffEmpty / sceMpegDelete for `0x001DBC30` / `0x001DBC40` / `0x001DBAD8`
  (from shape, order and use).
- That the black screen between the movies is the FromSoftware logo stage: inferred from its place and length;
  nothing visible is drawn there in the recomp, and what draws the logo on the PS2 was not looked up.
- One extra `sceMpegGetPicture` with no picture after the last one (upstream's presentation rule in HLE IsEnd), so
  one old slot is shown for one display period at the very end; whether the real decoder does the same: not checked.
- The opening FMV's own end and the title screen: the runs stopped at 17 s and 24 s. *ER-046 (section 11): the FMV did
  not end (its 4-byte program end code is never fed); fixed, the boot now reaches the title stage.*
- PCSX2 was not run again (the comparison uses ER-018's PINE log); sound never heard (muted); `ps2x_tests` not run.

## 11. ER-046: boot to the title screen (Thu 19 and Sun 22 Nov 2026)

Written by ER-046 (Opus 5.5, high), work Thu 19 Nov 22:00 to 22:35 and Sun 22 Nov 01:56 to 02:15 Eastern.
Question: does the opening FMV end and the boot reach the title screen (reference boot sequence (4))? **Short answer:
the FMV did not end, for a reason that only this file has: its last 4 bytes, the program end code, are never fed to
the demuxer. Fixed in a fourth local patch (`C:\rs\recomp\patches\er046_mpeg_seqend.patch`, described in
`tools/recomp/ER-046_mpeg_seqend_patch.md`): the FMV now ends as on PCSX2 and the boot reaches the title screen
stage, which shows nothing (black, where PCSX2 shows the white title screen); after about 22 s the game goes back to
its movies (attract loop).**

### 11.1 The boot flow (read from our split's asm; role names Unofficial)

`func_00101F20` runs the whole start-up in one function: `func_001C4FF0("AGETEC.PSS", ...)` (0x00101F7C), a loop
of `0x10E` = **270** frames at 0x00102018-0x00102300 (counter at `0x130(sp)`; this is the FromSoftware logo stage,
4.5 s, which matches the recomp's black gap, 10.4), then `func_001C4FF0("EROPEN.PSS", ..., 1)` (0x00102328; the last
argument makes it skippable: after 16 pictures, Start or Cross (`0x4008` in the pad word `D_0035B828`) asks the
player to stop), or `"ERDEMO.PSS"` instead (0x0010234C) when `0x14C(sp)` is non-zero; then the title setup from
0x00102360 and the title loop from 0x001023F0, which starts each frame with `func_00104378` (a VSync wait through
`func_001CEBE8(0)`) and reads the pad. The two file names are string literals at `0x00353FE0` / `0x00353FF0`, so
8.7's inference is confirmed.

### 11.2 The blocker

The player's main loop `func_001C5188` (8.2, 10.1) starts with the stream size from `sceLseek(fd, 0, SEEK_END)`
(`func_001C7470`), reads 64 KiB at a time with `sceRead` while the ring has room, subtracts what
`sceMpegDemuxPssRing` consumes, and leaves the loop **as soon as fewer than 5 bytes are left** (`slti $19, 5` at
0x001C52E0 / 0x001C5318). On the PS2 the end of input is then the sequence end code the game writes into its own
video buffer (`func_001C8A30`, 10.1), which the HLE does not read. ER-043's rule waits for the PSS program end code
`00 00 01 B9` instead.

| File | Size | Size mod 64 KiB | Result |
|---|---|---|---|
| `AGETEC.PSS` | 6,766,596 | 16,388 | the last read carries real data plus the end code; run 3: the last demux call took 212,996 bytes, total exactly 6,766,596, end seen |
| `EROPEN.PSS` | 60,620,804 | **4** | the last full read leaves only the 4-byte end code; the count drops to 4 and the loop ends before reading it; run 3: no demux call ever saw the end |
| `ERDEMO.PSS`, `TEXT0.PSS`, `TEXT1.PSS` | | 16,388 | not affected (not run) |
| `STAFF.PSS` | | 49,156 | not affected (not run) |

So the decoder thread (thread 5, entry `func_001C8B48`) sat in the HLE `sceMpegGetPicture` wait for ever (run 2:
status Waiting, reason Mpeg, pc 0x001C8C0C) after the 1,874th picture, the videoDec state stayed 2, the playing flag
stayed 1, and the main thread looped at the end check 0x001C5368 (10.1).

### 11.3 The fix (LuciDin's choice, Sun 22 Nov 2026, from three options: "Video B7 = end")

Every PSS file on the disc has exactly one video sequence, and its elementary stream ends with the sequence end
code `00 00 01 B7` as the last 4 bytes of the last video packet (only audio and padding follow: 17,451 bytes in
AGETEC, 255,101 in EROPEN). The HLE now counts the video as ended when the video data fed so far ends with that
code (any later video data clears it), drains the decoder, stops `sceMpegGetPicture` from waiting and lets
`sceMpegIsEnd` pass, for games that never start a `sceCdSt` stream (ER-043's case); `sceCdSt` games keep upstream's
rule. Audio after the code is still passed to the game. Details in `tools/recomp/ER-046_mpeg_seqend_patch.md`. The
other two options were a "short tail" rule (needs the file size in the MPEG HLE) and writing it down only.

### 11.4 Runs (muted, window on the secondary monitor, killed by PID; LuciDin's yes, runs paused by him after run 4)

| Run | Build | Result |
|---|---|---|
| 1 (Thu 22:12, 150 s) | ER-043 final | FMV visible from about 14 s to 65 s (bottom half), then black with static tiles to the end |
| 2 (22:16, 110 s) | + temporary state log (scheduler, every 60 VBlanks) | 11.2: FMV 1,874 pictures from VBlank 774 to about 4560, then stuck |
| 3 (22:20, 85 s) | + temporary demux log | 11.2: AGETEC fully demuxed with end seen, EROPEN's end never seen |
| 4 (22:23, 85 s) | same | ran slower (1,805 pictures at VBlank 5040), did not reach the end |
| 5 (Sun 01:59, 150 s) | fix, no logs | first 35 s as before; from 40 s the screen copy caught another window in front of the game, so those captures were deleted |
| 6 (02:02, 120 s) | fix + state log; capture with PrintWindow (the game window only) | **state 3 at VBlank 4560**, playing flag 0, frameCount reset (as PCSX2, 9.3); main thread at 0x001043A4 (inside `func_00104378`, the title loop's VSync wait) from VBlank 4560 to about 5900; the player starts again at about 5900 (Agetec logo at 100 s, about 460 VBlanks) and at about 6660 (gameplay footage with a HUD at 115 s) |
| 7 (02:05, 110 s) | final build (fix, no logs) | the FMV still playing at 110 s (slower than the other runs; cause not known) |
| 8 (02:08, 150 s) | final build | FMV to about 90 s; **plain black from 105 s to 135 s** (title stage, no static tiles); static tiles again at 150 s (player running) |

Why the main thread at 0x001043A4 is the title loop and not the logo loop (both call `func_00104378` first): the
logo loop runs before `EROPEN.PSS` and the EROPEN call returns only to the title setup at 0x00102358 (11.1), and the
log shows the main thread there right after the FMV's state 3, with the same stack pointer as in the logo stage
(`0x01EFFCA0`, the frame of `func_00101F20`).

### 11.5 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er046_mpeg_seqend.patch` | the `MPEG.cpp` change as a diff against its ER-043 state, CRLF kept (SHA-1 20013ace...); checked: applies there to a file identical to `game_build`'s, reverse-applies on `game_build` |
| `C:\rs\recomp\work_er046\` | `pre_diag\` (EeScheduler.cpp and MPEG.cpp as ER-043 left them), `base\` / `fixed\` (the patch ends), `check\` (apply test) |
| `C:\rs\recomp\scripts\er046_run.ps1`, `er046_run_pw.ps1` | run scripts (screen copy / PrintWindow; both now start the exe with its console window hidden, per LuciDin's rule of 22 Nov 2026: not yet tried in a run); `sheet.py` (contact sheets), `er046_fix.py` / `er046_fix2.py` (the edit, CRLF-safe), `er046_diag2.py` |
| `C:\rs\recomp\er046_r1_*.txt` ... `er046_r8_*.txt`, `C:\rs\recomp\shots\er046_r*` | logs, screenshots, contact sheets; build logs `C:\rs\recomp\er046_build1_diag.txt` ... `er046_build6_final.txt` |

`EeScheduler.cpp` is back to its ER-043 state (byte-identical to `pre_diag\`); the final exe has no diagnostics.

### 11.6 Not verified / Unconfirmed

- PCSX2 was not run: how long the title screen waits before the attract movies, and which movies follow (the
  recomp shows the Agetec logo, then gameplay footage with a HUD, likely `ERDEMO.PSS`: Unconfirmed; the flow from the
  title loop back to the movies was not traced).
- The title screen picture: nothing is visible (black) where PCSX2 shows the white title screen; not looked into
  (picture paths, ER-030 / ER-047 area). *ER-058 (section 12): fixed; five runtime faults, the logo too.*
- Run-to-run timing: the FMV ended at about 77 s (run 6) and about 90 s (run 8), and run 7 was slower still; not
  explained (the host clock drives guest time, 9.2; capture stalls or host load are guesses).
- That real libmpeg ends on the stream's own `B7` the same way (the game's own `B7` follows it at once, so the real
  decoder would most likely stop at the same picture): Unconfirmed.
- Sound never heard (muted); the console window during runs 5 to 8 (the scripts did not hide it then); `ps2x_tests`
  not run.

## 12. ER-058 (with ER-047): the FromSoftware logo and the title screen (Sun 22 Nov 2026)

Written by ER-058 (Opus 5.5, high), work 03:35 to about 05:20 Eastern. Question: why do the FromSoftware logo stage
(the 270-frame loop, 11.1) and the title screen show plain black, while the movies draw? **Short answer: five
faults in PS2Recomp's runtime, none in the game's own code. The game draws both screens itself (GIF packets it
builds and sends by DMA), not through the movie path; the runtime never sent those packets to the GS, put every
LoadImage texture at the wrong VRAM address, set up libgraph's double buffer with made-up values, showed 224-line
fields as 448 lines, and ignored the GS reset. With all five fixed (fifth local patch
`C:\rs\recomp\patches\er058_gs_dma.patch`, described in `tools/recomp/ER-058_gs_dma_patch.md`) the logo and the
title screen show as on PCSX2, both times round the attract loop. The movie pictures are not visible any more
(12.5, ER-030).**

### 12.1 What the two screens draw (read from our split's asm; role names Unofficial)

| Address | What it does |
|---|---|
| `func_00101F20` logo loop 0x00102018-0x00102300 | Per frame: `func_00104378` (VSync, `sceGsSetHalfOffset`, `sceGsSwapDBuff` for both dbuff structs `D_00202B00` / `D_00202D30`), pad read, then `sceGsSetDefLoadImage` / `sceGsExecLoadImage` of a 16x16 PSMCT32 CLUT to block 0x3B40, then 8 times: a 1024x64 PSMT8 strip (from the buffer at `D_0035B880` + 0x200050 + i * 0x10000) to block 0x1A40, and `func_00109398` to draw it. Waits on D2_CHCR.STR and GIF_STAT.APATH directly. Fade: vertex alpha 0 to 0x80 over the first 60 frames, out from frame 0xD3. Start / Cross (`0x4008`) leaves the loop |
| `func_00110748(0, 2, 0, 1, 0, 1)` (before the loop) | A+D packet: PABE 0 and ALPHA_1 = A Cs, B 0, C As, D Cd (0x48: additive), sent by `func_00104548` |
| `func_00109398` | Builds a GIF packet in scratchpad (`0x70002000` / `0x70003000`, alternating): A+D PRIM 0, TEX1 0, TEX0 0x80076805A9341A40 (TBP 0x1A40, TBW 16, PSMT8, 1024x64, TCC 1, MODULATE, CBP 0x3B40, CPSM CT32, CLD 4), CLAMP 0; A+D TEXCLUT 4, TEX2 (same value); then a PRE tag with PRIM 0x56 (sprite, TME, ABE, ST coordinates) and ST / RGBAQ / XYZF2 for two vertices; sends it with `func_00104478` |
| `func_00104478` / `func_00104548` | Wait for D2 idle, write D2_QWC and D2_MADR (`func_00104478`: scratchpad address with bit 31; `func_00104548`: also TADR = `D_0032EAE0`), then D2_CHCR = **0x105** (DIR 1, MOD 1 = chain, STR 1, tag field 0) |
| title loop 0x001023F0 | The same frame helpers; its art is PSMT8 at 0x1A40 / 0x2640 / 0x3B20 with CLUTs at 0x3B40 (CLD 1), 0x3C40 and 0x3FFC (CLD 2), blended subtractively (ALPHA 0x42) onto white |
| frame setup `func_001000C0` / `func_00100F70` | `sceGsSetDefDBuff(env, PSMCT32, 640, 224, ztest 3, zpsm 0x30, clear 1)` for both structs (arguments 5 to 7 in `$t0`-`$t2`, read from the run 1 log) |

So both screens use libgraph for the frame (double buffer, LoadImage) and the game's own packets for the drawing;
the movie player builds its own IMAGE packets and display env (8.2), which is why movies drew and these did not.

### 12.2 The five causes and fixes (all in the runtime; details in `tools/recomp/ER-058_gs_dma_patch.md`)

1. **LoadImage at 8 times the address.** The HLE `sceGsExecLoadImage` (and StoreImage) turned libgraph's `dbp`
   into `dbp * 2048 / 256`; the shipped `sceGsSetDefLoadImage` (0x001CEF98) puts `dbp` into BITBLTBUF.DBP as it is.
   Run 1's VRAM dumps: the logo CLUT sat at block 0x1A00 (0x3B40 * 8 & 0x3FFF), block 0x3B40 was empty, the title's
   "Newgame" art sat at 0x1200, and boot-time textures landed inside the frame buffers: **the "static tiles" seen
   since ER-018 were misplaced textures** (gone from run 3 on).
2. **The game's packets never reached the GS.** CHCR 0x105 with QWC / MADR set is chain mode started "in the middle
   of a tag": the DMAC sends the QWC qwords at MADR first and, as the tag ID held in CHCR is REFE (0), stops there.
   The runtime's chain branch ignored QWC / MADR and walked the stale chain at TADR. Run 2: the scratchpad packet
   held exactly the tags of 12.1, yet the GS saw no vertex kick in any logo or title frame. Fixed in the chain
   branch (QWC first, then stop on REFE / END / IRQ with TIE, else continue at TADR). After it (run 3) the logo and
   the title appeared, but twice, one above the other.
3. **libgraph's double buffer made up.** The HLE `sceGsSetDefDBuff` read ztest / zpsm / clear from the stack (the
   game passes them in registers), put both buffers at FBP 0, enabled both display circuits (PMODE 0x8007) with
   DISPLAY MAGH 0, and built no clear sprite; `sceGsSwapDBuff` applied 8 registers and ignored the giftag;
   `sceGsPutDrawEnv` read its 8 pairs starting at the giftag; `sceGsSetDefDrawEnv` asked zbufaddr with the wrong
   registers; `sceGsSetDefClear` did nothing. All five now follow the shipped code (0x001CE8D8, 0x001CEB88,
   0x001CE7F0, 0x001CE608, 0x001CFC28, with zbufaddr 0x001CFB60): buffers at FBP 0 and 0x46 (640x224 each), PMODE
   0x66, the clear sprite sent with the draw env by GIF DMA.
4. **Fields shown as frames.** The display is interlaced with SMODE2.FFMD = 1 and DH 447 for a 224-line buffer
   (libgraph's `sceGsSetDefDispEnv` sets DH = 2h - 1 in this mode), so the GS reads 224 consecutive lines per
   field. The runtime's presenter read 448, i.e. the buffer and the next one below it (FBP + 0x46), hence the
   doubled logo and title in run 4. It now reads (DH + 1) / 2 lines and doubles each line (line doubling is my
   presentation choice: **Unofficial**). Run 5: logo centred and single, title clean.
5. **GS reset ignored.** The second logo of the attract loop (after the title and an Agetec movie) came out black
   on grey in runs 5 and 6 (LuciDin noticed it first). Run 8 log: the first logo loads its CLUT with CLD 4 (CBP0 =
   0x3B40); the title loads its own at the same CBP with CLD 1 (CBP0 unchanged); the second logo's CLD 4 finds CBP ==
   CBP0 and skips the reload, so it is drawn through the title's CLUT (index 0 black instead of white). Blend (0x48)
   and clear colour (black) were right. PCSX2 shows the second logo white on black (12.4). The shipped
   `sceGsResetGraph` (0x001CE130), which the movie player calls at every start, writes GS CSR = 0x200 (RESET); the
   runtime ignored it. The HLE `sceGsResetGraph` now resets the GS backend's internal state (CLUT buffer, CBP0 /
   CBP1, texture cache, transfer state) in mode 0. That a GS reset clears CBP0 on the console is **Unconfirmed**
   (inferred from PCSX2's picture and the CSR write). Run 9: the second logo is white on black.

### 12.3 Runs (Sun 22 Nov 2026, muted, window on the secondary monitor, console hidden, killed by PID; LuciDin's yes, from run 3 on "as needed")

| Run | Build | Result |
|---|---|---|
| 1 (03:49, 120 s; my pipeline mistake ended the script at 14 s, the same process was then captured to 120 s and killed by PID) | temporary log (swap / LoadImage / draws / D2 kicks) + VRAM dumps | no draws at all in logo or title frames; LoadImage at 8x the address (12.2 item 1); frame buffers unchanged from swap 200 to 1800 |
| 2 (04:08, 120 s) | fix 1 + more logging (GIF tags, scratchpad packet dump, kicks) | the packets are right but never processed: chain mode (item 2) |
| 3 (04:24, 120 s) | fixes 1, 2 + logging | **logo and title visible** (doubled); LuciDin drove the menus (Load screen shows) |
| 4 (04:31, 98 s) | fixes 1-3 | logo / title doubled (item 4); LuciDin started NEWGAME: the game thread later stopped at a missing recompiled function (12.5); window closed at about 98 s |
| 5 (04:36, 120 s) | fixes 1-4 | logo centred, title clean; FMV invisible; second logo inverted (LuciDin driving) |
| 6, 7 (04:40, 04:51; 150 s) | + pad input off (`PS2X_NO_PAD_INPUT`) | no-input sequence: logo 12-18 s, FMV invisible to 81 s / 132 s (run-to-run variation, ER-059), title about 20 s, attract: Agetec, **second logo inverted**, next movie |
| 8 (05:01, 210 s) | fixes 1-4 + CLUT / clear / blend log | item 5's cause |
| 9 (05:10, 210 s) | final: fixes 1-5, no logs | logo 9-18 s, title 78-96 s, second logo 105-108 s **white on black**, title again 168-186 s; movies invisible |

The exe's console window stayed hidden in every run (`-WindowStyle Hidden` with redirected output works; item 7 of
the handoff paragraph). Screenshots `C:\rs\recomp\shots\er058_r*`, contact sheets `er058_r3_sheet.png` to
`er058_r9_sheet.png`.

### 12.4 Reference: PCSX2 (LuciDin ran it, Sun 22 Nov 2026, about 04:54 Eastern, no input; window captured every 2 s by a read-only watcher, `C:\rs\captures\er058\pcsx2\`)

Agetec logo; FromSoftware logo, white on black, centred; opening FMV (about 58 s); title (about 20 s); Agetec logo;
**FromSoftware logo again, white on black**; gameplay demo with HUD (about 57 s, likely `ERDEMO.PSS`: Unconfirmed);
title again; then story text over pictures (likely `TEXT0.PSS` / `TEXT1.PSS`: Unconfirmed). This also answers part
of ER-059 (the attract order; the recomp now shows the same order, with the movies invisible). PCSX2 is installed at
`C:\Users\lukea\Games\Emulated\Playstation 2` (`pcsx2-qt.exe`; LuciDin, 22 Nov 2026).

### 12.5 Left for other cards

- **Movie pictures (ER-030).** With fix 4 the movies are not visible at all; before it only their bottom half
  showed. That half was an artefact of the 448-line read: the presenter showed FBP 0 with FBP 0x46 below it. So the
  movie draws its half pictures into memory that the corrected presentation does not show from the displayed
  buffer. What it draws where (FRAME, coordinates, the field bit CSR.FIELD it uses to pick a half packet) is not
  traced. LuciDin chose to keep fix 4.
- **NEWGAME (run 4).** After NEWGAME and loading (`VOICE\VOICEALL.ADX` opened), the game thread stopped at a
  missing recompiled function: `JAL 0x001D73D0` from 0x00123CAC (`[guest-branch:missing-target]`).
- HLE `sceGszbufaddr` (w / h from `$a2` / `$a3`, byte-packed gparam) and the HLE `sceGsSetDefDBuffDc` /
  `sceGsSetDefDrawEnv2` built around it: not used by this game, left as they are. HLE `sceGsResetGraph`'s PMODE /
  SMODE2 A+D writes to 0x41 / 0x42 (ER-018) are still there.

### 12.6 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er058_gs_dma.patch` | fixes 1-5 as a diff against the ER-046 state of five runtime files (SHA-1 61b6d8de...); checked: applies to copies of those files giving `game_build`'s files, reverse-applies on `game_build` |
| `C:\rs\recomp\patches\er058_local_run_nopad.patch` | run convenience: `PS2X_NO_PAD_INPUT=1` ignores the host pad and keyboard (SHA-1 cf343911...) |
| `C:\rs\recomp\work_er058\pre_diag\`, `fixed\` | the files before ER-058 (patch base) and after |
| `C:\rs\recomp\scripts\er058_fixes.py` | makes the five fixes from the base files (CRLF-safe); `er058_diag.py`, `er058_fix1_diag2.py`, `er058_diag3.py` (temporary logging), `er058_vram.py` (VRAM dump decoder: PSMCT32 frames, PSMT8 with CT32 CLUT), `er058_run.ps1` (run script, pad off), `er058_finish.ps1`, `er058_watch_pcsx2.ps1` |
| `C:\rs\recomp\er058_r1_*.txt` ... `er058_r9_*.txt`, `er058_build*.txt` | run and build logs |
| `C:\rs\captures\er058\` | decoded frames / textures from run 1 (`r1_*.png`), PCSX2 captures (`pcsx2\`); the raw VRAM dumps of run 3 (runs 1-2 dumps deleted after decoding) |

### 12.7 Not verified / Unconfirmed

- That a GS reset clears CBP0 / CBP1 on the console (fix 5), and how much else of the GS state a reset clears.
- Line doubling (fix 4) is a presentation choice; the console shows each field on its own lines (interlaced).
- Whether the DMAC also sends the MADR data first when CHCR's held tag is CNT / NEXT / REF (fix 2 then continues
  at TADR, as the hardware manual's chain description implies): only REFE (0) was exercised.
- The two logo stages and the title compared with PCSX2 by eye only (window captures), not pixel by pixel; the fade
  timing was not measured.
- Sound never heard (all runs muted); `ps2x_tests` not run against the patched runtime.

## 13. ER-074: past NEWGAME (Sun 22 Nov 2026)

Written by ER-074 (Opus 5.5, high), work 13:56 to 14:58 Eastern. Question: why does the game thread stop after
NEWGAME at `[guest-branch:missing-target] kind=DirectCall op=JAL source=0x123cac target=0x1d73d0` (12.5)? **Short
answer: 0x001D73D0 (libvu0, `sceVu0Normalize` by the analyzer's name, Unconfirmed) is one of three functions our
split writes as data blocks, and `syms_to_csv.py` passed only FUNC symbols to PS2Recomp, so it had no body. With the
three blocks given function boundaries and Normalize recompiled from the shipped code, NEWGAME loads and the opening
in-engine cutscene runs (15 min, no fault; subtitles advance). The next stop: the cutscene shows only the sky, where
PCSX2 shows the ship, the characters, the sea and the coast; and it runs at single-digit FPS.** No PS2Recomp runtime
change was needed; the fix is in our `tools/recomp/syms_to_csv.py` and `make_configs.py` (described in
`tools/recomp/ER-074_data_blocks.md`).

### 13.1 Cause

`docs/toolchain.md` 6.1 lists three blocks that spimdisasm labels as data (`dlabel`, `STT_OBJECT`, still named
`func_*`): `func_001D73D0` (56 bytes), `func_001D7658` (120) and `func_001DECA0` (88). The first two each hold a VU0
`vsqrt` with a non-zero `fsf` field (`0x4A2503BD`, `0x4BA703BD`), which rabbitizer flags as invalid; PS2Recomp's own
decoder ignores the field and translates them. The third holds a 16-byte constant (`0x00FF00FF` x 4) that the code
loads with `lq` and also runs through (as `dsra32 $zero, $ra, 3`, a no-op) before its `jr ra`. Only 0x001D73D0
mattered for NEWGAME: the game calls it from 20+ sites (the NEWGAME path at 0x00123CAC in `func_00123C28`); 0x001D7658
is called only by the HLE'd `sceVu0RotMatrixZ / X / Y`, and 0x001DECA0 already had a stand-alone entry
(`entry_1deca0_0x1decf8`, the analyzer's `_copyRefImage` entry point) with the same instructions.

### 13.2 The fix

| Change | Effect |
|---|---|
| `syms_to_csv.py`: also the `func_*` OBJECT symbols in executable sections; address names for every row | CSV: 3,609 functions, exactly the ER-008 list plus the three rows (the decomp's 13 newer names such as `sqrtf` / `dpadd` are not passed on: a generated `sqrtf` could clash with the C runtime) |
| `make_configs.py`: `DROP_STUBS` removes `sceVu0Normalize@0x001D73D0` from the analyzer's stubs | Normalize runs as recompiled shipped code. The HLE handler normalises all four components by a 4-component length and returns zero below 1e-6; the shipped code normalises xyz by the xyz length and writes w = 0 (our reading of the encodings; the generated C++ matches it instruction by instruction). `_sceVu0ecossin` stays HLE (wrong calling convention, but unreachable, see the patch note) |
| Generated output | Against ER-043's: 3 new files, 1 removed, 4 changed (two renamed tail calls in libmpeg `func_001DDD80`, registration, two headers); 3,359 recompiled, 250 stubs, 0 decode failures, 0 unhandled instructions. `game_build` held exactly ER-043's output before (all 3,608 runner files compared) |
| Build | `build_game.bat`, 0 errors (`C:\rs\recomp\er074_build1.txt`); rebuilt with the audio switch (`er074_build2_audio.txt`) |

### 13.3 Runs (Sun 22 Nov 2026, window on the secondary monitor, console hidden, killed by PID; LuciDin drove with pad input and sound on, his request)

| Run | Time | Result |
|---|---|---|
| 1 | 14:31, killed at about 56 s on LuciDin's word ("being odd") | LuciDin: no Agetec logo, "hung" after the FromSoftware logo. Both expected at this stage: the movies are invisible since ER-058 (ER-030), and the invisible opening FMV ran for 81 s to 132 s in ER-058's runs. Log identical to ER-058's runs |
| 2 | 14:32, window closed at 62 s | The faded FromSoftware logo stayed on screen from about 20 s to 60 s (ER-058 run 9 showed plain black during the FMV). Not chased (13.5) |
| 3 | 14:33:58 to 14:48:58 (extended from 8 to 15 min on LuciDin's word; `er074_attach.ps1`) | LuciDin skipped the invisible FMV to the title screen and chose NEWGAME: **loading, then the opening cutscene**: from about 90 s a letterboxed scene (dark top edge, then grey cloudy sky) that changes slowly; the subtitle "I gotta be going, now." at about 811-840 s. No `missing-target`, no exception in the logs. LuciDin: single-digit FPS; **no sound heard** with `PS2X_AUDIO=1` |

Captures: `C:\rs\recomp\shots\er074_r1_*` to `er074_r3_*`, contact sheet `er074_r3_sheet_30s.png`; logs
`C:\rs\recomp\er074_r*_*.txt`.

### 13.4 Reference: PCSX2 (LuciDin drove, Sun 22 Nov 2026, about 14:52 Eastern, sound on)

The same cutscene frame, with the subtitle "I gotta be going, now.": a sailor (the boat's captain: Unconfirmed
reading) on the deck of a small sailing boat, sail and mast behind him, sea and a coastline, under the same cloudy
sky (LuciDin's screenshot, `C:\rs\captures\er074\pcsx2_luci_newgame_cutscene.webp`; PCSX2 at 60 FPS). LuciDin:
"Characters and the ship should be visible over the sky". So in the recomp the sky (a background layer) draws, and
**every 3D model is missing**: ship, character, sea surface, coast. The read-only window watcher
(`er074_watch_pcsx2.ps1`) saved no captures this time (cause not looked into).

### 13.5 Next stops (written down, not chased)

1. **3D models missing.** Reading (Unconfirmed): the models go through VU1 (the game's 4 VU microprograms in
   `.DVP.overlay`, ER-002) by VIF1 DMA and XGKICK (PATH1), which the runtime runs in its VU1 / VIF1 interpreter; none
   of that was exercised before NEWGAME. Where it breaks (VIF1 DMA not sent, microprogram not uploaded, XGKICK not
   reaching the GS, or VU0 / libvu0 maths giving degenerate matrices: the whole of libvu0 except Normalize is HLE'd)
   is not known.
2. **Speed.** Single-digit FPS in the cutscene (the subtitle came about 13 min after launch). Candidates
   (Unconfirmed): the VU1 interpreter ("performance is very bad", PS2Recomp README), the CPU GS backend.
3. **libvu0 HLE.** The analyzer binds about 40 libvu0 functions to HLE handlers; both of the two checked are wrong for
   this game (Normalize, ecossin). The rest (ApplyMatrix, MulMatrix, RotMatrix*, CameraMatrix, ViewScreenMatrix,
   RotTransPers, ...) feed exactly the 3D path of item 1.
4. **No sound** with the audio device open: the runtime has no SPU2; its audio backend plays VAG samples it catches
   through a guessed sound-RPC path, while the game's own IOP sound modules (SDRDRV, FSIOPSND, MODHSYN) run in the
   IOP interpreter (`SPU:T/O` printed at boot in every run since ER-058).
5. Run 2's frozen faded logo during the FMV, where ER-058 run 9 showed black: one run only, pad / sound on; not
   chased.

### 13.6 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\work_er074\` | `split_functions.csv`, configs, `out_split` (final), `out_split_withstub` (Normalize still HLE, for comparison), `pre_er074\` (the replaced generated files), `pre_audio\` (`ps2_runtime.cpp` before the audio switch), `recomp_split.log` |
| `C:\rs\recomp\patches\er074_local_run_audio.patch` | `PS2X_AUDIO=1` run switch, diff against the ER-058 state of `ps2_runtime.cpp` (SHA-1 f5997866...); checked: reverse-applies on `game_build` |
| `C:\rs\recomp\scripts\er074_run.ps1`, `er074_attach.ps1`, `er074_watch_pcsx2.ps1` | run script (`-Pad`, `-Sound`), run extender, PCSX2 watcher |
| `C:\rs\captures\er074\` | LuciDin's PCSX2 screenshot |

### 13.7 Not verified / Unconfirmed

- The names `sceVu0Normalize`, `_sceVu0ecossin`, `_copyRefImage` (the analyzer's database).
- That the recompiled Normalize gives the console's results bit for bit: PS2Recomp's `vsqrt` takes `max(0, x)` (the
  VU takes `|x|`; the input is a sum of squares here) and its `vdiv` returns 0 for x / 0 (the VU returns the signed
  maximum; with `vmulq` on a zero vector both give zero, but not checked by a test).
- Whether the cutscene's camera, timing and subtitle order match PCSX2 beyond the one frame compared.
- The other two data blocks were not exercised (0x001D7658 unreachable; 0x001DECA0 unchanged).
- Sound (nothing heard); `ps2x_tests` not run; the FMV is still invisible (ER-030).

## 14. ER-099: PCSX2 memory cards in the recomp (Sun 22 Nov 2026)

Written by ER-099 (Opus 5.5, high), work 14:59 to 15:21 Eastern. Question: can a save made in PCSX2 be loaded in
the recomp, so live gameplay can be tested without playing from NEWGAME (as Project Twinblade's port takes DuckStation
cards)? **Short answer: yes. With `PS2X_MC0_IMPORT` / `PS2X_MC1_IMPORT` pointing at a copy of a PCSX2 card (8 MB
`.ps2` image or PCSX2 folder card), the game's card poll finds the saves, CONTINUE lists them, and LuciDin loaded one
into gameplay (Waterfall Cavern, pause menu working; stats as in PCSX2, text spacing off). 3D models are still missing
(ER-102).** One local runtime change, `C:\rs\recomp\patches\er099_mc_import.patch` (described in
`tools/recomp/ER-099_mc_import.md`); our cross-check reader `tools/recomp/ps2mc.py`.

### 14.1 How the game reaches its cards in the recomp

- The game uses libmc only. The analyzer binds its 18 `sceMc*` functions to the runtime's HLE handlers
  (`Stubs/MemoryCard.cpp`, 3.1); the IOP side's card requests (`PS2IopHostAdapter::memoryCard`) call the same
  handlers. MCMAN / MCSERV are loaded into the IOP interpreter (3.4) but carry no card traffic.
- A card is **a host folder**: port 0 `C:\rs\recomp\boot\mc0`, port 1 `boot\mc1` (from the ELF's folder), both empty
  since ER-008; files and save folders are host files and folders; GetDir reports host times read as local time;
  GetInfo always says formatted, 8,192 free clusters. No image, FAT or ECC.
- The game polls both ports on its title / Load screens: GetInfo, then `GetDir '/BISLUS-20015??'` with up to 8
  entries (every run since ER-008: 0 entries). Save folders are `BISLUS-20015nn`, each holding `BISLUS-20015nn`
  (59,392 bytes), `ETERNAL.ICO` (37,152) and `icon.sys` (976) (read from LuciDin's cards: file names and sizes only).

### 14.2 LuciDin's PCSX2 cards (PCSX2 2.5.185, `memcards\`; copied unchanged to `C:\rs\captures\cards\`, SHA-1s compared)

| Card | Form | Contents (by `ps2mc.py`) |
|---|---|---|
| Slot 1 `Mcd001.ps2` | 8 MB image with ECC (8,650,752 bytes), format 1.2.0.0, 8,192 clusters, alloc 41-8135 | `BISLUS-2001500` (Eternal Ring) and two other games' saves; ECC: 724 pages read, 0 bad chunks |
| Slot 2 `p.ps2` | PCSX2 folder card (`_pcsx2_superblock`, `_pcsx2_index` per folder) | `BISLUS-2001500` to `BISLUS-2001507` (8 Eternal Ring saves, written 27 Apr to 2 May 2025) |

On the image the stored stamps sit 13 h after LuciDin's local time and 9 h after UTC (the PS2's Japan-time clock:
Unconfirmed reading); PCSX2's `_pcsx2_index` keeps the same stored stamp as `timeModified` written as if UTC (the
value is the host file time + 9 h on all 8 saves), and its keys are NUL-padded 32-byte names.

### 14.3 The import (LuciDin's choices, 22 Nov 2026: test card `p.ps2`; "fresh copy each launch")

At the first use of a port whose variable is set, the runtime empties `boot\mc<port>_import` and fills it from the
card (image: superblock, indirect FAT, directory entries, ECC check; folder card: copy without `_pcsx2_*`), sets each
host time so GetDir reports the card's stored stamp, and serves that folder as the port's card. The source is opened
for reading only; saves made in the recomp go to the copy and are replaced at the next launch. Without the variable
nothing changes (as shipped). Details, limits and the reproduce steps: `tools/recomp/ER-099_mc_import.md`.

### 14.4 Runs (Sun 22 Nov 2026, window on the secondary monitor, console hidden, muted, killed by PID; LuciDin's yes)

| Run | Time | Setup | Result |
|---|---|---|---|
| 1 | 15:10:13, window closed by LuciDin at 260 s | card 1 = `Mcd001.ps2`, card 2 = `p.ps2`, `-Pad` (LuciDin drove) | Import: image 3 folders / 12 files, ECC 0 bad; folder card 8 folders / 24 files. **GetDir now returns 1 (port 0) and 8 (port 1).** LuciDin: the saves show on CONTINUE; a save loads into gameplay: Cain Morgan level 1, HP 64/64, Waterfall Cavern, 1st day, pause menu draws and responds ("kind of matches, but there's some spacing issues"); **no 3D models** (as ER-074). Log: Open, Read 260 bytes, Close, Open, Read 59,392 bytes (a whole save file), Close, all succeeding; no `missing-target` |
| 2 | 15:18:15, 30 s, no pad | as run 1, after the index-key fix | Host times equal the card stamps: image entries = their stored "modified" stamps; folder card = `_pcsx2_index` values (e.g. `BISLUS-2001504`: folder 07:47:43, `ETERNAL.ICO` 07:47:41, `icon.sys` 07:47:42, save 07:47:43 on 3 May 2025). In run 1 the folder card's files had fallen back to host time + 9 h (2 s later) because the index keys are NUL-padded; fixed |
| 3 | 15:18:46, 30 s, no pad | no variables (as shipped) | No `[MC-import]` line; GetDir 0 on both ports; `boot\mc0` / `mc1` still empty |

Cross-check: `ps2mc.py` on each card and `ps2mc.py --plain` on the runtime's import folder list the same files with
the same sizes and SHA-1s (both cards, after run 2). Captures: `C:\rs\recomp\shots\er099_r1_*` (LuciDin's screenshot
of the pause menu is in the session only); logs `C:\rs\recomp\er099_r*_*.txt`; builds `er099_build1.txt`,
`er099_build2_index.txt` (0 errors).

### 14.5 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er099_mc_import.patch` | the change, diff of `Stubs/MemoryCard.cpp` against e5636981 (SHA-1 95efca17...); applies forward to a copy of the original, reverse-applies on `game_build` |
| `C:\rs\recomp\scripts\er099_run.ps1` | run script: `-Mc0` / `-Mc1 <card>` plus `er074_run.ps1`'s switches |
| `C:\rs\captures\cards\` | copies of LuciDin's two cards (`src_sha1.txt`: SHA-1s of the originals); game data, never in git |
| `C:\rs\recomp\boot\mc0_import`, `mc1_import` | the last import (refilled at every launch with the switch) |
| `C:\rs\recomp\scratch\MemoryCard.cpp.er099_orig` | the file before the change |

### 14.6 Not verified / Unconfirmed

- Which save LuciDin loaded (card and slot) and that every value in it reaches the game unchanged beyond the file
  bytes (the files match bit for bit; the stats were compared by eye against his memory of the save).
- Saving from the recomp to an imported card (write path not exercised); a card the game finds full, unformatted
  or damaged; ECC errors (none on this card; the import counts them and does not correct them).
- That the PS2 stores Japan time (the 9 h offset is read from LuciDin's card and PCSX2's index only); the fallback
  for folder-card files with no index entry rests on it.
- The text spacing LuciDin saw in the menus (not chased: expected at this stage, his word).
- The runtime's card model itself, unchanged: fixed attributes and created = modified in GetDir, name order instead
  of card order, constant free space in GetInfo, `mc0:` file I/O not redirected (Eternal Ring does not use it).

## 15. ER-103 / ER-102: the libvu0 HLE audit and the 3D models (Sun 22 Nov 2026)

Written by ER-102 + ER-103 (Opus 5.5, high), work 17:08 to about 18:10 Eastern. Questions: which of the analyzer's
libvu0 HLE bindings are right for this game (ER-103), and why the opening cutscene and gameplay draw only the sky
(ER-102)? **Short answer: 14 of the 28 bound libvu0 functions match the shipped code, 14 do not. With the wrong ones
recompiled from the shipped code (11) or rewritten to it (3), the models draw: the opening cutscene shows the sea,
the coast, the cliffs and the boat with its sail (run 1). An A/B run with the old bindings (runs 2b, 3) shows the
cause: the game's model path (VIF1 DMA, the VU1 microprograms, XGKICK into PATH1) worked all along, and the geometry
reached the GS, transformed by wrong matrices, so nothing landed on screen.** Changes: `tools/recomp/make_configs.py`
(`DROP_STUBS`), tenth local patch (a fix) `patches/er103_libvu0_vf0.patch` (vf0 in every context, the three clip handlers);
described in `tools/recomp/ER-103_libvu0_vf0.md`.

### 15.1 The audit (ER-103)

Each bound function's shipped code (the decomp's `asm/nonmatchings/sdk/libvu0/`, read only) against its handler
in `ps2xRuntime/src/lib/Kernel/Stubs/VU.cpp`. Names are the analyzer's (**Unconfirmed**); "game calls" counts the
direct `jal` / `j` sites outside libvu0 in the generated code (indirect calls not counted). Readings of the
VU0 macro code are ours. "match" allows last-bit rounding differences and the divide-by-zero edge (the HLE, like
PS2Recomp's `vdiv`, returns 0 where the VU returns the signed maximum; `docs/recomp_opcodes.md` F5).

| Address | Analyzer name (Unconfirmed) | Game calls | Shipped code (our reading) | HLE handler | Verdict | Now |
|---|---|---|---|---|---|---|
| 0x001D7310 | sceVu0ApplyMatrix | 0 | out = v.x row0 + v.y row1 + v.z row2 + v.w row3 | same | match | HLE |
| 0x001D7340 | sceVu0MulMatrix | 5 | each row of a2 times a1: out = a2 . a1 | out = a1 . a2 | **differs** (order) | recompiled |
| 0x001D73A8 | sceVu0InnerProduct | 0 | xyz dot product, in $f0 | 4-component dot | **differs** | recompiled |
| 0x001D73D0 | sceVu0Normalize | 38 | xyz / xyz length, w = 0 | 4-component | differs (ER-074) | recompiled (ER-074) |
| 0x001D7408 | sceVu0TransposeMatrix | 0 (1 in libvu0) | MMI transpose | same | match | HLE |
| 0x001D7450 | sceVu0InversMatrix | 11 | transpose 3x3, column 3 = 0, row 3 = -(t . row j), w kept | same | match | HLE |
| 0x001D74C0 | sceVu0DivVector | 0 | v * (1 / $f12), four lanes | same (0 for a zero divisor) | match (zero divisor aside) | HLE |
| 0x001D74E0 | sceVu0DivVectorXYZ | 10 | xyz * (1 / $f12), w kept | same | match (zero divisor aside) | HLE |
| 0x001D7500 | sceVu0InterVector | 0 | a * t + b * (1 - t), four lanes | same | match | HLE |
| 0x001D7588 | sceVu0TransMatrix | 13 | copy, row 3 xyz += v | same | match | HLE |
| 0x001D75C8 | sceVu0CopyMatrix | 29 | 4 x lq / sq | memcpy | match | HLE |
| 0x001D7630 | sceVu0UnitMatrix | 0 (3 in libvu0) | identity | same | match | HLE |
| 0x001D7658 | _sceVu0ecossin | 0 (3 in libvu0) | register helper: vf6.x angle, a3 sign flag; vf4 = (sin, cos, 0, 0), vf5 = 0 | reads $f12, writes *$a0 | **differs** (ABI) | recompiled |
| 0x001D76D0 / 7778 / 7820 | sceVu0RotMatrixZ / X / Y | 23 / 25 / 27 | out = src . R, R from the helper | same R from std::cos / std::sin | **differs** (precision, range) | recompiled |
| 0x001D78C8 | sceVu0RotMatrix | 0 | Z (v.z), Y (v.y), X (v.x) | same order | differs via the three | recompiled |
| 0x001D7918 | sceVu0ClampVector | 0 | max($f12), min($f13), four lanes | same | match | HLE |
| 0x001D7940 | sceVu0CameraMatrix | 0 | rows: N(up x fwd), fwd x .., N(fwd); trans eye; invert | 4-component normalise | **differs** (fwd.w != 0) | recompiled |
| 0x001D79F0 | sceVu0NormalLightMatrix | 0 | rows N(-l) (xyz, w = 0), row 3 = (0,0,0,1), transpose | 4-component, w kept | **differs** (l.w != 0) | recompiled |
| 0x001D7AB0 | sceVu0LightColorMatrix | 0 | four rows copied | same | match | HLE |
| 0x001D7B18 | sceVu0ViewScreenMatrix | 2 | as the HLE (scale . proj, 9th float at 0(sp)) | same | match | HLE |
| 0x001D7C20 | sceVu0DropShadowMatrix | 0 | two modes, EE FPU | same terms | match (rounding of 1 - d - 1, -1/d . -d) | HLE |
| 0x001D7DB0 / 7E08 | sceVu0RotTransPersN / RotTransPers | 0 | flag 0: vftoi4 xyzw; flag != 0: vftoi0 zw | flag reversed | **differs** | recompiled |
| 0x001D7E70 | sceVu0InterVectorXYZ | 0 | xyz lerp, w = a.w | same | match | HLE |
| 0x001D7EB8 / 7F00 | sceVu0ClipScreen / ClipScreen3 | 0 | sticky ZS / SS of v.xyw - 0 and 4096 - v.xy | |x|, |y| > 4096 codes 1-15 | **differs** | handler fixed |
| 0x001D7F60 | sceVu0ClipAll | 0 | per vertex t = M v; inside when t - lo t.w, t.w - lo.w, hi t.w - t, hi.w - t.w all > 0 | x, y only, inclusive | **differs** | handler fixed |

The functions the game calls are MulMatrix, Normalize, InversMatrix, DivVectorXYZ, TransMatrix, CopyMatrix, the
RotMatrix X / Y / Z trio and ViewScreenMatrix. Of these, MulMatrix (reversed operands; upstream reports the same,
#361 / #363) and the RotMatrix trio were wrong; Normalize was already recompiled by ER-074. The libvu0 functions
outside the bindings (0x001D7388 OuterProduct, 0x001D7528 / 7540 / 7558 / 7570 Add / Sub / Mul / Scale, 0x001D75B8,
0x001D75F0-7620 FTOI / ITOF, 0x001D7E50, 0x001D7EA0, 0x001D7FF0) were recompiled all along. The sdk-vudev stubs at
0x001D5230-0x001D5868 (`sceDevVu0*`, `sceVu0MemWriteQ` / `ReadQ`, `sceDevVu1*`) are outside this audit.

**vf0.** `R5900Context`'s constructor zeroed vf0 and `EeScheduler::startThread` builds each thread's context
with it (`docs/recomp_opcodes.md` F3, planned for ER-036), so recompiled VU0 code on a created thread read vf0.w = 0.
The patch pins (0, 0, 0, 1) in the constructor. Run 1 showed that the game drives VU1 from the main thread (EE thread
1, whose context always had vf0 set) and starts six threads at boot (entries 0x001C5798 and 0x001C8B48, three times
each; what they run is not read), so this fix is not what brought the models back (15.3); it protects any VU0 code
those threads run.

### 15.2 Runs (Sun 22 Nov 2026; console hidden, killed by PID or closed by LuciDin; **sound on and the window on the main monitor at LuciDin's request**; card 2 = `p.ps2`; LuciDin drove)

Builds: 1 = the ER-103 changes plus temporary counters (`PS2X_ER102_DIAG=1`: DMA starts per channel and mode,
VIF1 opcodes, MPG / MSCAL, VU1 runs, XGKICK packets, GIF packets per path, StartThread); 2 = the same with the ER-074
libvu0 bindings put back (the vf0 fix and the clip handlers kept), so only the bindings differ; 3 = final, no counters.

| Run | Start | Build | What LuciDin did / saw | Counters at the end |
|---|---|---|---|---|
| 1 | 17:28:39, about 140 s (window closed) | 1 | NEWGAME (he meant CONTINUE): **the cutscene shows the models**: sea, coast, cliffs, boat and sail; "there WAS a flicker but it's stable now, albeit slow and no sound" | VIF1 chain DMAs 2,648; VU1 microprogram starts 32,505 (all at 0x1000, every run ended by its E bit, none hit the 65,536-cycle budget); XGKICK 1,678,528 packets / 649 MB into PATH1; PATH3 114,038 packets; no fault |
| 2 | 17:36:28 to 17:40:30 | 2 | missed the title screen; the attract loop came back; no VU1 work (0 MSCAL) | not a comparison (no NEWGAME) |
| 2b | 17:44:59 | 2 | NEWGAME: **only the sky, no models** (as ER-074) | VU1 starts 285, XGKICK 55,252 packets / 27 MB into PATH1: the models are sent and kicked |
| 3 | 17:46:18 | 2 | CONTINUE, loaded the Waterfall Cavern save: **no models**; the pause menu draws ("a bit off", as ER-099) | VU1 starts 4,062 (3,789 at 0x1000, 273 at 0x2000), XGKICK 357,720 packets / 115 MB |
| 4 | 17:52:57, about 4 min (window closed) | 3 | CONTINUE, loaded a save (a beach area): **gameplay draws in 3D**: sand, sea, cliff, sky, HUD (HP 865, MP 947) (LuciDin's screenshot `C:\rs\captures\er102\luci_r4_gameplay_beach.png`); "It runs extremely slow, but it does indeed run" | no counters; no fault in the logs |

At boot the game uploads its microprograms by VIF1 MPG (seven uploads: 167, 148, 148, 220, 167, 148 and 146
instructions to VU1 addresses 0x1000, 0x0000, 0x0000, 0x2000, 0x1000, 0x0000 and 0x3000) through four chain DMAs
(CHCR 0x1C5: chain, TTE, TIE). In the scenes it sends chain DMAs with UNPACK (V4-32, 0x6C), MSCAL 0x1000 and MSCNT
(0x17), and the microprogram kicks its GIF packets. D_CTRL = 3 (no MFIFO). Captures `C:\rs\recomp\shots\er102_r*`,
logs `C:\rs\recomp\er102_r*_*.txt`.

### 15.3 Cause of the missing models

Runs 2b and 3 against run 1: the same VIF1 / VU1 / XGKICK traffic reaches the GS in both builds, and only the
libvu0 bindings differ. So the break was in the matrices the game builds on the EE with libvu0, which the
microprograms then apply: with the HLE `sceVu0MulMatrix` the product came out in the other order (and the HLE
rotation matrices from `std::cos` / `std::sin` instead of the shipped series), and the vertices ended up off
screen or degenerate. Which of the eleven changes matters most (MulMatrix alone or with the RotMatrix trio) was not
isolated; the reading that it is MulMatrix is **Unconfirmed**. The sky is drawn without these matrices (PATH3).

### 15.4 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er103_libvu0_vf0.patch` | the runtime change (copy in `patches/`) |
| `C:\rs\recomp\work_er102\` | `cfg_split.toml`, `out_split` (generated, 11 changed functions), `pre_er102\` (the two runtime files before the patch), `pre_er102_gen\` (the ER-074 generated files used for the A/B build), `pre_diag\` (runtime files before the temporary counters) |
| `C:\rs\recomp\scripts\er102_diag.py` | inserts / removes the temporary counters (`include/er102_diag.h`, deleted after the runs) |
| `C:\rs\recomp\scripts\er102_run.ps1` | run script: `er099_run.ps1` plus `-Diag` and `-MainMonitor` |
| `C:\rs\recomp\er102_build1_diag.txt`, `er102_build2_ab.txt`, `er102_build3_final.txt`, `er102_r*_*.txt` | build and run logs (0 errors) |
| `C:\rs\captures\er102\` | LuciDin's run 4 screenshot |

### 15.5 Not verified / Unconfirmed

- The analyzer's names for all libvu0 functions; the readings of the shipped VU0 code (cross-checked against the
  generated C++ for the eleven recompiled ones only).
- The models compared with PCSX2 by eye, one cutscene frame (LuciDin's screenshot of 13.4, the recomp's at 80 s);
  not pixel by pixel; the character models were not checked separately; gameplay (run 4) by LuciDin's eye and one
  screenshot, no PCSX2 frame of the same place.
- The flicker at the start of run 1 (models blinking on and off, then steady: LuciDin) was not traced.
- Speed (still slow: ER-104) and sound (none, with `PS2X_AUDIO=1`: ER-105), the invisible movies (ER-030): not
  touched.
- The rewritten clip handlers and the recompiled InnerProduct, CameraMatrix, NormalLightMatrix, RotTransPers / N and
  RotMatrix are not called by the game directly, so not exercised. ClipAll with a count of 0 loops 2^32 times on the
  console (by the shipped code); the handler stops at the first unreadable vertex instead.
- The vf0 fix: only that the six created threads exist; whether they run VU0 code was not checked.
- `ps2x_tests` not run.

## 16. ER-030: the movie pictures (Sun 22 and Mon 23 Nov 2026)

Written by ER-030 (Opus 5.5, high), work Sun 22 Nov 2026, 18:04 Eastern, to Mon 23 Nov, about 02:30 Eastern (with a
break from about 21:30 to 02:10, LuciDin away). Question: why are the movie pictures invisible since ER-058's
presenter fix (12.5)? **Short answer: one runtime fault. The movie player's draw env sets TEST_1 = 0 (depth test
off); PS2Recomp's CPU GS backend ignored TEST.ZTE and read ZTST 0 as NEVER, so not one movie sprite pixel was ever
written. With ZTE honoured (eleventh local patch `patches/er030_zte_off.patch`, described in
`tools/recomp/ER-030_zte_patch.md`) the Agetec logo, the opening FMV and the attract loop's movies show, matching
PCSX2; the FromSoftware logo, the title and gameplay draw as before.** The "correct half picture" seen before ER-058
was not the movie's output at all, but its raw texture upload in VRAM below the field buffers (16.2).

### 16.1 How the player draws a picture (read from our split's asm; role names Unofficial)

| Address | What it does |
|---|---|
| `func_001C53D8` | setup: `func_001C5F40(env D_0034D020, x 0, y 0, w 640, h 448, 640, 448)`, `func_001C6530` (clear), then per display slot two packets from `func_001C6160`: at slot + 0x40 with flag 0, at slot + 0x1AB40 with flag 1 |
| `func_001C5F40` | env +0x28 = 0 and +0x2C = 0x46 (the two field buffers' FBP), `sceGsResetGraph(0, 1, 2, 1)`, `sceGsSetDefDispEnv(env, CT32, 640, 224, 0, 0)`, DISPFB FBW 10, `sceGsPutDispEnv`; then a GIF packet (D2 normal mode, 6 qwords) with PRMODECONT 1, **XYOFFSET_1 (0, 0)**, **FRAME_1 FBP 0 FBW 10 CT32**, **TEST_1 = 0**, CLAMP_1 clamp / clamp. No ZBUF write |
| `func_001C6530` | GIF packet (7 qwords): SCISSOR_1 0..640 / 0..896, a clear sprite over 640 x 448, then **SCISSOR_1 0..639 / 0..447** |
| `func_001C6160` flag 0 (slot + 0x40) | BITBLTBUF DBP 4480 DBW 10 CT32, TRXREG 16 x 16; then 40 columns x 28 rows of: TRXPOS (col * 16, row * 16), TRXDIR 0, IMAGE GIFtag of 64 qwords, REF to the macroblock (1 KiB each); then TEXFLUSH, TEX0_1 (TBP 4480, TBW 10, CT32, 1024 x 1024), TEX1_1 (bilinear), one sprite: XY (0, 224)-(640, 448), UV (0, 1.5)-(640, 449.5) |
| `func_001C6160` flag 1 (slot + 0x1AB40) | no upload; the same texture state and one sprite XY (0, 0)-(640, 224), UV (0, 0.5)-(640, 448.5) |
| `func_001C6E30` VBlank handler | reads CSR.FIELD (bit 13). Field 0 and slot state 2: DISPFB FBP = env +0x28 (0), sends the flag-1 packet (lines 0-223 = FBP 0, the picture's even lines), slot state 1. Field 1 and slot state 1: DISPFB FBP = env +0x2C (0x46), sends the flag-0 packet (upload, then lines 224-447 = FBP 0x46, the odd lines), slot state 0; the GIF-end handler `func_001C6F50` then frees the slot |

So one 640-wide frame at FBP 0 holds both 224-line field buffers (FBP 0x46 starts at line 224: 0x46 pages = 7 page
rows of 32 lines); the sprites shrink the 448-line picture to each field's 224 lines with half-line texture offsets,
and each field shows the buffer drawn in its own VBlank. The texture at TBP 4480 sits right below the two buffers
(lines 448-895 of the same 640-wide layout).

### 16.2 Cause and fix

`GSCpuBackend::WritePixel` took the depth method from TEST bits 17-18 (ZTST) alone. TEST_1 = 0 has ZTE 0 (no depth
test), which the backend read as ZTST 0 = NEVER: every movie pixel was dropped. The GS manual describes ZTE 0 as depth
test off; PCSX2's software renderer passes every pixel and writes no Z when ZTE = 0 (`GSRendererSW`,
`GetScanlineGlobalData`). The patch does the same. Not writing Z matters: the player sets no ZBUF and inherits
libgraph's (ZBP 0x8C after the logo and title, the same address as TBP 4480), so a Z write would overwrite the
texture being sampled. Whether the console writes Z with ZTE = 0: **Unconfirmed** (PCSX2 does not).

The earlier sightings fit: before ER-058 the presenter read 448 lines from DISPFB; with DISPFB = FBP 0x46 that is
lines 224-671, whose lower half (lines 448-671) is the top half of the freshly uploaded texture. That is the "top half
of the Agetec logo, correct, briefly" (ER-018, LuciDin) and the FMV "bottom half correct" (ER-043): the IMAGE upload
was right all along; the sprites never drew.

### 16.3 Runs (console hidden, killed by PID or closed by LuciDin; LuciDin's yes for each)

| Run | Start (Eastern) | Build | Setup | Result |
|---|---|---|---|---|
| 1 | Sun 20:55, 150 s | fix + temporary ZTE counter | muted, secondary monitor, no pad | **Agetec logo (4-10 s), FromSoftware logo, opening FMV (24-98 s: lake, pier, pavilion, the hero, the ring), title, attract Agetec**; an FMV frame matches ER-058's PCSX2 capture (12.4) by eye. Counter: only the movie draws with ZTE 0 (FRAME FBP 0, ZTST 0; ZBUF 0 for the first movie, 0x8C later); logo and title draw with ZTE 1 |
| 2 | Sun 21:00, 195 s | same | sound on, main monitor, pad on, card `p.ps2` (LuciDin's choice) | LuciDin loaded the Waterfall Cavern save: menus and gameplay draw with ZTE 1 only, so the fix does not change them. LuciDin: a subtle shake of the whole picture (16.4) |
| 3 | Sun 21:05, 215 s | final (no counter) | muted, main monitor, pad on, `p.ps2` | **Start during the FMV froze the game** on an FMV frame (process alive, one core busy, window responding) (16.4) |
| 4 | Sun 21:14, 115 s | A/B: without the fix (ER-102 state) | as run 3 | Start skipped the invisible FMV to the title; shake: LuciDin not sure |
| 5 | Sun 21:23, 185 s | fix + temporary movie state log | as run 3 | Start skipped the FMV (decoder state 1 at VBlank 2978, display queue 5 to 0 in 10 VBlanks, state 3); the attract loop's demo movie (gameplay footage with HUD) shows too; LuciDin loaded the Tower of Storms save. Shake seen on logos and FMV |
| 6 | Mon 02:21, 195 s | same | as run 3 | three Start skips (FMV, attract Agetec, attract demo), each clean in 10-11 VBlanks; no freeze |

Screenshots `C:\rs\recomp\shots\er030_r*`, contact sheets `er030_r1_sheet.png` to `er030_r5_sheet.png`; logs
`C:\rs\recomp\er030_r*_*.txt`.

### 16.4 Left open (written down, not traced)

- **Freeze after Start in the opening FMV:** once in five skips with the fix (run 3), none in the four later skips
  (runs 5, 6), none in one skip without it (run 4). Where it hung is not known (run 3 had no log). A reading to test
  (**Unconfirmed**): after a skip the decoder thread (priority 0) busy-waits without yielding at 0x001C8B80 until the
  display queue is empty, and only the VBlank and GIF-end interrupt handlers (queued, run at guest checkpoints) can
  empty it; the VBlank handler sends only when the HLE `sceGsSyncPath(1)` reports D2 / GIF idle. A window in which a
  pending transfer is not processed while the decoder spins would hang it, and the extra drawing per field could
  make that window likelier. The state log (`C:\rs\recomp\scripts\er030_diag2.py`) is ready for the next try.
- **Subtle picture shake** on the logos and the movies (LuciDin, runs 2 and 5). Not caused by this fix (the logos
  draw with ZTE 1). Reading (**Unconfirmed**): the display alternates two fields whose content sits half a line
  apart (the movie's even / odd picture lines; libgraph's half offset for the logo), which a TV interleaves; ER-058's
  presenter (12.2 item 4, Unofficial) line-doubles each field on its own, so the picture bobs by a line. A bob
  offset by field in the presenter would be the likely fix.
- Thin black edges at the left, right and bottom of the movie picture compared with PCSX2's frame: not checked.

### 16.5 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er030_zte_off.patch` | the fix (copy in `patches/`) |
| `C:\rs\recomp\work_er030\` | `pre\` (the backend before the fix, patch base), `fixed_gs_cpu_backend.cpp`, `pre_diag2\` (scheduler and GS stub before the state log), `r6_state.txt` |
| `C:\rs\recomp\scripts\er030_fix.py` | makes the fix from the base file (CRLF kept) |
| `C:\rs\recomp\scripts\er030_diag.py`, `er030_diag2.py` | the temporary ZTE counter and movie state log (insert / `remove`) |
| `C:\rs\recomp\scripts\er030_run.ps1` | run script (`er102_run.ps1` with `-Diag` for `PS2X_ER030_DIAG=1`) |
| `C:\rs\recomp\er030_build*.txt`, `er030_r*_*.txt` | build logs (final build `er030_build7_final.txt`, 0 errors) and run logs |

### 16.6 Not verified / Unconfirmed

- Whether the console writes Z with ZTE = 0 (16.2); PCSX2's hardware renderer was not read.
- The movies compared with PCSX2 by eye only (one FMV frame, the Agetec logo), not pixel by pixel; movie timing and
  audio not checked (muted, or no sound in the recomp).
- Gameplay unchanged: shown by the counter for the menus and one save location (run 2, Waterfall Cavern), not for
  every scene; runs 5 and 6 (Tower of Storms and others) by eye only.
- The cause of the run 3 freeze and of the shake (16.4).
- The final build (no diagnostics) ran only in run 3; runs 5 and 6 used the same fix plus the state log.
- `ps2x_tests` not run.

## 17. ER-104: speed (Mon 23 Nov 2026)

Written by ER-104 (Opus 5.5, high), work Mon 23 Nov 2026, 02:31 to 04:04 Eastern and from 11:03 (paused overnight at
LuciDin's word). Question: where does the host time go once the 3D models draw, and what would 60 FPS (LuciDin's
target, as on PCSX2: 16.7 ms of host time per game frame) need? **Short answer: in gameplay one host thread does all
guest work, and it is busy: the VU1 interpreter takes about half of it and the CPU GS backend about 40%; recompiled EE
code, the scheduler, the IOP interpreter and logging together take under 5%. A twelfth local patch with three
speed-ups that change no result (proven) plus `/Ob2` for the runtime library brings a standing gameplay frame from 83
to 65 ms of host work (about 1.28x); 60 FPS still needs about 4x more, from structural work on VU1 and GS (17.5).**
Patch `patches/er104_speed.patch`, described in `tools/recomp/ER-104_speed_patch.md`.

### 17.1 Method

- **Threads.** The runtime runs every guest EE thread, the IOP interpreter (`advanceIopEeCycles`), VIF1, the VU1
  interpreter and the CPU GS backend on one host thread, `GameThread`; PATH1 drawing even happens inside the VU1 run
  (XGKICK, `finishXgkick`, GIF arbiter, `GSCpuBackend::Submit`). The main thread only presents (raylib).
- **Profiler.** No install and no admin rights (WPR / xperf are present but need elevation): our own sampler
  `tools/recomp/er104_sampler.cpp` opens the exe by PID, suspends `GameThread` at 250 Hz, walks its stack with DbgHelp
  and the exe's PDB, resumes it, and writes folded stacks plus each thread's CPU time per 5 s window;
  `tools/recomp/er104_report.py` sorts each sample into a subsystem by the innermost frame that names one. A stack walk
  costs about 1 ms, so the sampled thread is suspended about 25% of the time: shares are valid, frame rates from
  sampled runs are not.
- **Counters.** A temporary diagnostic (`C:\rs\recomp\scripts\er104_diag.py`, `er104_stats.h`; removed before the final
  build) printed once per 60 VBlanks: VBlanks, DISPFB1 changes seen at VBlanks (one per finished game frame), calls of
  the HLE SwapDBuff / SyncV / PutDispEnv / PutDrawEnv, VU1 runs, XGKICKs and bytes, PATH3 bytes, GS primitives and
  pixels, checkpoints, and (from run 6) the time `GameThread` spent in `EeScheduler::waitForEvent` (guest idle).
  With `PS2X_ER104_FAST=alt` it flipped the speed-up switch every 1200 VBlanks, for A/B runs in one scene.
- **Metric.** The game paces itself to VBlank, so its frame rate only takes values 60/n (15 = a frame every 4 fields,
  12 = every 5); flip counts hide gains inside one step. The measure used is **busy time per frame** = (wall time -
  time in `waitForEvent`) / frames. Guest idle is 8-11% of wall time even at 12-15 frames/s: the game waits for the
  next VBlank after each frame.
- **Scene.** Gameplay from LuciDin's PCSX2 card `p.ps2` (ER-099), the same save each run, LuciDin standing still or
  doing the same camera turn. In this spot a frame holds about 640 VU1 microprogram runs, about 1,700 GS primitives
  and about 550,000 pixel writes.

### 17.2 Where the host time goes

Gameplay, standing (run 8, `/Ob2` build, speed-ups alternating; shares of busy time from the sampler, converted to
milliseconds with the busy time per frame of the unsampled run 6b):

| Subsystem | Before the speed-ups (78 ms frame, `/Ob2`) | After (65 ms frame) | Share of the 16.7 ms budget, after |
|---|---|---|---|
| VU1 interpreter | 41.9 ms (53.7%) | 33.4 ms (51.3%) | 200% |
| GS backend: triangle setup, texture sampling, filtering ("other" + "triangle") | 13.3 ms | 14.3 ms | 86% |
| GS backend: pixel write (depth test, blend, swizzled stores) | 7.5 ms | 7.7 ms | 46% |
| memcpy / memset (texture page cache; before: also the XGKICK clear) | 8.9 ms | 2.7 ms | 16% |
| Lock waits (GS backend mutex held by the presenter) | 1.3 ms | 1.5 ms | 9% |
| Recompiled EE code + EE memory access + scheduler / checkpoints + HLE | 1.9 ms | 2.2 ms | 13% |
| IOP interpreter | 1.1 ms | 1.2 ms | 7% |
| GS transfers, sprites, GIF / frontend | 1.5 ms | 1.5 ms | 9% |
| VIF1 | 0.5 ms | 0.6 ms | 4% |
| Logging / console | under 0.2% | under 0.2% | about 0 |

Inside the VU1 interpreter the cost is its cycle model, not the arithmetic: `commitReadyPipelines` (20% of busy time
before the patch, 12% after: it is still called every VU cycle), `run`, `calculatePairReadyCycle` (stall check per
instruction pair), `normalizeOperand`, `calculateFmacExactResult` and `updateFmacFlags` (exact FMAC rounding and
flags), `queueVfWrite`. In the GS backend: `DrawTriangle`, `SampleTexture` with `lerpChannel` (before the patch its
`lroundf` call alone was about 3.6%), `LookupCLUT`, `GSMem` reads and the swizzled `WriteCT32` / `WriteZ24`.

Other scenes (run 1, before the patch, sampler on): the movies keep their 30 pictures a second; their time is the GS
backend (sprite drawing with bilinear sampling, and the texture page cache copies: about 30% memcpy), no VU1. The
title, menus and loading are light. Run 1's gameplay spot (LuciDin's choice of save) ran 5.4 frames/s with the
sampler attached; its shares matched the table (VU1 48%, GS about 39%).

A heavier state was seen in runs 6b and 7, about 160 s after launch while standing still: busy time per frame rose
about 50% with the same VU1 runs and primitives per frame. Not looked into (17.5).

### 17.3 The patch and the numbers before / after

Three changes that leave every guest-visible result as it was, behind `PS2X_SPEEDUPS` (unset or `1` = on, LuciDin's
ruling Mon 23 Nov 2026; `0` = the original code; `check` = on with proof checks), and `/Ob2` for the runtime library
(CMake option `PS2X_RUNTIME_OB2`, ON in `tools/recomp/build_game.bat`, LuciDin's ruling). Details:
`tools/recomp/ER-104_speed_patch.md`.

1. VU1: the per-cycle pipeline commit pass is skipped while no queued result is due (earliest ready cycle tracked).
2. VU1: XGKICK start no longer zeroes its 64 KiB packet buffer (about 7,000 times a second, about 450 MB/s of memset).
3. GS: bilinear filtering rounds with an exact inline `lroundf`.
4. `/Ob2` for `ps2_runtime` (RelWithDebInfo uses `/Ob1`; `/fp:precise` and the other flags unchanged).

Busy time per frame, standing (runs 6b and 7, the first 160 s; each 20 s period ran one mode):

| Build | Speed-ups off | Speed-ups on |
|---|---|---|
| `/Ob1` (before ER-104) | **83 ms** | 69 ms |
| `/Ob2` | 78 ms | **65 ms** (final) |

The camera-turn runs (3, 4, 5; one mode per run, LuciDin turning the camera the same way each time) agree in frames
per second: standing 11.6 / 13.7 / 15.0, turning 10.9 / 12.9 / 13.9 (off / on / on + `/Ob2`).

Proof that nothing changes: the inline rounding equals `clampU8(lroundf(v))` for all 4,278,190,082 non-NaN floats and
every NaN, under both round-to-nearest and round-toward-zero (`C:\rs\recomp\work_er104\round_test.cpp`); run 9 with
`PS2X_SPEEDUPS=check` (gameplay, camera turn, walking) checked 617,514,096 skipped commit passes over 1,154,533 VU1
runs: no entry would have committed, and no XGKICK submitted bytes it had not written. Run 10 (final build, no
diagnostics): gameplay draws as before (LuciDin: "looked the same").

### 17.4 Runs (Mon 23 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each; LuciDin drove)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1 | 02:42:47 | before ER-104 + counters | sampler 250 Hz, whole run; FMV skipped, CONTINUE, a save | profile (17.2); gameplay 5.4 frames/s with the sampler; LuciDin closed it at 120 s |
| 2 | 03:19:05 | speed-ups (`/Ob1`) + counters, alternating | meant to stand still (LuciDin moved) | not a clean A/B; closed at 120 s |
| 3 / 4 | 03:21:54 / about 03:24 | the same, speed-ups off / on | the same save, 15 s still, one camera turn, still | 17.3 |
| 5 | 03:26:50 | `/Ob2` + speed-ups on | the same | 17.3 |
| 6 / 6b | 03:29:22 / 03:30:36 | `/Ob2`, alternating, idle timing | 6: turned by mistake, relaunched; 6b standing | busy time per frame (17.3) |
| 7 | 03:36:55 | `/Ob1`, alternating, idle timing | standing | busy time per frame (17.3) |
| 8 | 03:45:23 | `/Ob2`, alternating, sampler | standing | budget table (17.2) |
| 9 | 04:00:24 | `/Ob2`, `PS2X_SPEEDUPS=check` | camera turn, walking | 0 violations |
| 10 | 11:03:39 | final (speed-ups default on, `/Ob2`, no diagnostics) | load the save, look around | draws as before; no fault in the logs |

Logs `C:\rs\recomp\er104_r*_stdout.txt` / `_stderr.txt`, screenshots `C:\rs\recomp\shots\er104_r*`, sampler output
`C:\rs\recomp\work_er104\er104_r1_samples.txt` and `er104_r8_samples.txt`; builds `C:\rs\recomp\er104_build*.txt`
(final: `er104_build8_final.txt`, 0 errors).

### 17.5 What 60 FPS needs: options per hot spot (estimates are Unconfirmed until measured)

From 65 ms to 16.7 ms is about 3.9x. VU1 (33 ms) alone is twice the budget, the GS backend (about 24 ms with its
memcpy and lock waits) 1.4x. Either both get several times faster, or they run in parallel on separate host threads
and each fits the budget on its own.

| Hot spot | Option | Kind | Expected | Cost |
|---|---|---|---|---|
| VU1 | **Static recompilation of the game's VU1 microprograms** (the four programs of `.DVP.overlay`, uploaded by the seven MPG transfers of 15.2) into C++, with stalls and latencies resolved at translation time like the EE recompile; the interpreter kept as the reference and fallback, with a check mode comparing both per run | AS if exact | the largest gain (an order of magnitude is typical for translation against an interpreter: Unconfirmed) | large: a new subsystem (Opus high or xhigh, several sessions) |
| VU1 | Faster interpreter with the same results: advance several cycles at once when no pipeline entry or XGKICK is pending, precomputed hazard masks per decoded pair, cheaper exact FMAC paths, cross-file inlining | AS | 1.5-2.5x (Unconfirmed) | medium (Opus high) |
| VU1 | VU1 on its own host thread, overlapping the EE as on the console, syncing on VIF1 status, FBRST and MSCAL waits | timing changes: EX first | overlap only (the EE side is small here) | medium-large |
| GS | **GS on its own host thread** (a packet queue, like PCSX2's MTGS), syncing on readbacks (StoreImage, local-to-host), FINISH / SIGNAL / LABEL and the presenter; frame time becomes about max(EE + VU1, GS) | AS if the sync points are complete | up to 1.6x now; more once VU1 is fast | medium-large (Opus high) |
| GS | Faster CPU rasteriser with the same output: span setup per triangle instead of a `WritePixel` call with per-pixel scissor and state decoding, a decoded texel cache, band-parallel rasterising on worker threads | AS | 2-4x (Unconfirmed) | medium-large |
| GS | GPU (hardware) renderer | output differs: EX | the largest | very large |
| GS | Texture page cache: one 8 KiB page recopied at every miss (2.7 ms here, about 30% in the movies); several pages, or direct reads (direct reads differ only when a primitive samples a page it draws into: check first) | AS after a check | 2-3 ms per frame | small |
| Presenter | `UploadFrame` holds the GS backend mutex while it reads VRAM: copy under a short lock, convert outside | AS | about 1.5 ms per frame | small |
| Build | LTCG (`/GL`) for the runtime (cross-file inlining: `normalizeOperand` is called from the VU1 upper / lower files) | AS | 5-10% (Unconfirmed) | small; longer links |
| Build | `/arch:AVX2` | may change float results (contraction): EX until shown otherwise | unknown | small |
| EE / IOP | recompiled code 1.4 ms, scheduler 0.2 ms, IOP 1.2 ms per frame | | not a limit now (ER-044's cycle costs will not change speed) | |

Also seen: PATH1 drawing runs inside the VU1 run, which sets round-toward-zero (`fesetround(FE_TOWARDZERO)` in
`VU1Interpreter::run`), while PATH3 drawing runs in round-to-nearest, so the rasteriser's float maths can round
differently by path. Pre-existing, not changed; whether it changes any pixel is Unconfirmed.

### 17.6 Files

| File | What |
|---|---|
| `patches/er104_speed.patch` | the change (SHA-1 e887a7b5...); working copy in `C:\rs\recomp\patches\` |
| `tools/recomp/er104_sampler.cpp`, `er104_report.py`, `er104_fps.py` | the sampler, the category report, the frame-rate reader (ours, in git) |
| `tools/recomp/build_game.bat` | now passes `-DPS2X_RUNTIME_OB2=ON` (same edit in `C:\rs\recomp\build_game.bat`) |
| `C:\rs\recomp\work_er104\` | `baseline\` (the exe and PDB before ER-104), `speed_ob1\`, `speed_base\` / `speed_new\` / `pre_speed\` (patch base and result), `pre_diag\`, the sampler build, `round_test.cpp`, `busy.py`, `periods.py`, `budget.py`, `build_game_er104.bat` |
| `C:\rs\recomp\scripts\er104_speed.py`, `er104_diag.py`, `er104_stats.h`, `er104_run.ps1` | the source edits, the temporary counters (insert / restore), the run script (`-Stats`, `-Profile`, `-Fast alt / 0 / 1 / check`) |

### 17.7 Not verified / Unconfirmed

- The cutscene after NEWGAME was not profiled (LuciDin chose gameplay first; the cutscene still has model faults);
  gameplay was measured in one area of one save, standing and with one camera turn.
- The heavier state about 160 s in (17.2): cause not looked into.
- The speed-up estimates in 17.5 are not measured.
- Busy time counts lock waits as busy, and any wait outside `waitForEvent` (none seen in the profiles).
- That `/Ob2` changes no result rests on MSVC's `/fp:precise` rules (no contraction without `/arch:AVX2`), not on a
  pixel comparison.
- PCSX2 was not run (60 FPS from LuciDin and the card brief).
- `ps2x_tests` not run.

## 18. ER-036: three EE opcode fixes (Mon 23 Nov 2026)

Written by ER-036 (Opus 5.5, high), work Mon 23 Nov 2026 from 12:15 Eastern. Question: fix the three opcode bugs
ER-020 found by reading (`docs/recomp_opcodes.md` F1, F2, F4; F3, vf0, was fixed by ER-103) and show the boot and
gameplay are no worse. **Short answer: fixed in a thirteenth local patch, `patches/er036_opcode_fixes.patch`
(translator and runtime macros; base e5636981); the C++ is regenerated (162 files change, all explained) and the game
rebuilt. In run 1 the boot, title and gameplay from a save look as before and the speed is about the same; the
attack animations, broken before, now play normally (LuciDin). No unaligned 128-bit access was seen.** Details of the
change: `tools/recomp/ER-036_opcode_fixes.md`.

### 18.1 The fixes

| Finding | Before | After | Where |
|---|---|---|---|
| F1 `sqrt.s` (59 sites, 44 game functions) | root of `$f0` (the translator read the fs field, which the R5900 leaves 0) | root of ft: `FPU_SQRT_S(ctx->f[12])` at 52 sites, `f[20]` at 6, `f[2]` at 1 | `ps2xRecomp/src/lib/fpu_translator.cpp` |
| F2 `cvt.w.s` (423 sites) | `(int32_t)nearbyintf(x)`: round to nearest; host UB out of range | `ps2_fcvt_w`: truncation for exponent field <= 157 (|x| < 2^31), else 0x7FFFFFFF / 0x80000000 by sign (exponent 255 included) | `ps2xRuntime/include/ps2_runtime_macros.h` |
| F4 `lq` / `sq` / `lqc2` / `sqc2` | 16 bytes at the unaligned address (fast path); exception (slow path) | `PS2_ADDR128(addr)` = `addr & ~15` on all four, both paths; an unaligned address is counted per PC | translator `instruction_translator.cpp`, runtime macros |

The `cvt.w.s` rule is PCSX2's EE FPU interpreter's (`CVT_W` in `pcsx2/FPU.cpp`, master at commit 6d05c7e, read
through api.github.com on Mon 23 Nov 2026 with LuciDin's yes; GitHub's robots.txt points crawlers to the API). The
same file's `SQRT_S` reads Ft and gives 0 for an exponent-0 operand and sqrt(|ft|) otherwise, as the runtime's
`ps2_fsqrt` already did. Neither rule was checked against hardware (ER-037's harness).

Checks: the generator was rebuilt from `game_build`'s sources (`game_build\out\recomp`; the clean `PS2Recomp` tree
stays at e5636981) and run on ER-102's config: 3,609 functions, 3,370 recompiled, 239 stubs, 0 decode failures, 0
unhandled instructions. 162 of 3,612 output files differ from ER-102's, and undoing the two translator changes
textually leaves 0 differences (`normalize_check.py`), so the rebuilt generator is otherwise identical. 878 sites
now pass through `PS2_ADDR128`; the 11 constant-address 128-bit sites are all aligned and keep their fast path.
Host test (`work_er036\unit\cvt_test.cpp`, `/fp:precise`): `ps2_fcvt_w` equals an independent saturating-truncation
reference on all 2^32 bit patterns; 201,326,592 patterns below 2^31 in magnitude change result against the old
macro; `ps2Addr128` masks as expected. Game build `C:\rs\recomp\er036_build1.txt`: 0 errors (the header change
recompiles every generated file).

### 18.2 Run (Mon 23 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`, `PS2X_LOG_UNALIGNED128=1`; LuciDin's yes; LuciDin drove)

| Run | Start | What | Result |
|---|---|---|---|
| 1 | 12:52:32, window closed by LuciDin at about 150 s | logos, movies, title, CONTINUE, a save, gameplay | LuciDin: logos, movies and title as before; speed about the same; **the attack animations are now normal rather than broken**. Gameplay draws with HUD (screenshot at 145 s: a cave, HP 865, MP 947). **0 unaligned 128-bit accesses** (no `[unaligned128]` line); no fault in the logs |

LuciDin ruled out a longer counter run (cutscene, combat, walking) until the game runs at shipped speed: combat is
too slow to play now. Logs `C:\rs\recomp\er036_r1_stdout.txt` / `_stderr.txt` / `_script.txt`, screenshots
`C:\rs\recomp\shots\er036_r1_*`.

Which fix mended the attack animations was not isolated (no A/B run). `sqrt.s` is the likelier reading (59 sites in
44 game functions, all fed the wrong operand, against `cvt.w.s`'s off-by-one on fractions): **Unconfirmed**.

**Update (ER-037, Mon 23 Nov 2026): settled the other way.** A blind A/B with a diagnostic build that can undo either
fix at run time (four runs, labels shuffled, LuciDin drove the Waterfall Cavern save): `sqrt.s` bug back = normal,
`cvt.w.s` bug back = broken, both back = broken, neither = normal. **The `cvt.w.s` fix mended the attack animations.**
Details: `docs/recomp_opcodes.md` 7.4. The same harness (7.2) also checked both rules against PCSX2: `cvt.w.s`
34 / 34 bit-identical with PCSX2's interpreter and recompiler; `sqrt.s` right for every ordinary operand, with edge
differences (exponent-255 operands, -0, the last bit) listed there as N4 / F8.

### 18.3 Files (outside git)

| File | What |
|---|---|
| `C:\rs\recomp\patches\er036_opcode_fixes.patch` | the change (copy in `patches/`, SHA-1 abba3179...) |
| `C:\rs\recomp\work_er036\` | `pre\` (the three files before the patch), `build_recomp_er036.bat` and `build_recomp.txt` (the generator build), `cfg_split.toml`, `out_split\` (generated), `recomp_run.txt`, `changed_files.txt`, `normalize_check.py`, `unit\` (the host test), `applytest\`, `ps2EntryRunner_pre_er036.exe` (the exe before ER-036) |
| `C:\rs\recomp\scripts\er036_run.ps1` | run script: `er099_run.ps1` plus `-Unaligned` |

### 18.4 Not verified / Unconfirmed

- The `cvt.w.s` and `sqrt.s` rules against hardware (PCSX2's interpreter is the reference used; ER-037 compared
  both with PCSX2 by measurement, `docs/recomp_opcodes.md` 7.2; hardware itself still not).
- The unaligned counter covered the boot and about a minute of gameplay in one area; the cutscene after NEWGAME,
  combat and other areas were not run with it, so "the game never issues an unaligned 128-bit access" is
  **Unconfirmed** beyond that run.
- Which fix changed the attack animations (18.2): **answered by ER-037** (`cvt.w.s`); still no frame-by-frame
  comparison with PCSX2.
- Speed by LuciDin's eye only (no busy-time measurement; the change adds one test and branch at 878 sites, which is
  not expected to be visible).
- `ps2x_tests` not run.

## 19. ER-142: GS capture and deterministic replay benchmark (Mon 23 Nov 2026)

Written by ER-142 (Opus 5.5, medium), work Mon 23 Nov 2026 from 16:42 Eastern. Question: record one gameplay
frame's GS input inside the port and replay it offline through the same CPU GS backend, deterministically, with a
VRAM hash and a time per replay, so that ER-141 / ER-143 (and ER-139's proofs) can A/B exactly. **Short answer: done.
A fourteenth local patch, `patches/er142_gs_capture.patch` (off by default: `PS2X_GS_CAPTURE=<folder>`, F9 arms),
records a frame at the GS frontend's entry points; the tool `er142_gs_replay` (same `ps2_runtime` library as the
game) replays it. A gameplay frame (Waterfall Cavern, `p.ps2`) replays to the same local-memory SHA-256 every time,
in fresh processes too, and that hash is the live game's own; all 9 presented frames match the live ones. One replay
takes about 71-75 ms, of which about 43 ms are the presenter's 9 latches and about 30 ms the frame's drawing.**
Details of the change and the file format: `tools/recomp/ER-142_gs_capture.md`.

### 19.1 Where the recorder sits

Every GS input in this runtime goes through a public method of the GS frontend (`GS` in `gs/gs_frontend.cpp`): PATH3
DMA and the GIF arbiter (`processGIFPacket`), PATH1 XGKICK from the VU1 interpreter (`processGIFPacket`, inside the
VU1 run), native image uploads and packed packets from `ps2_memory.cpp`, A+D writes from the HLE libgraph stubs
(`writeRegister`), clears, GS resets, local-to-host reads, and the presenter's latch on the main thread. Local memory
is written by nothing else (checked: `getGSVRAM` is used only to hand the buffer to the GS). The recorder sits in
those methods and records the outermost call per thread, in the order the calls took the GS lock.

The state a later call can read, and so the start state of a capture: the frontend's members, the CPU backend's
CLUT buffer and CBP0 / CBP1, its transfer state and local-to-host buffer, **its texture page cache** (an 8 KiB page
copy that only TEXFLUSH and resets invalidate, so a stale page is part of the real state and decides texels), the 4
MiB of local memory, the privileged registers (the presenter reads PMODE / SMODE2 / DISPFB / DISPLAY / BGCOLOR, which
the EE writes outside the GS: recorded whenever they change), and the host MXCSR (PATH1 drawing runs inside the VU1
interpreter's round-toward-zero, PATH3 in round-to-nearest: recorded whenever it changes; the five captures hold 11 to
19 such changes per frame).

A capture starts at the first GS call after a buffer swap (DISPFB1 changes) and ends at the next swap: one game
frame. While it records, the presenter holds the GS lock for its whole latch, so each presented frame is taken at one
point of the stream; the live presented frames are then exactly comparable (they are, 19.3).

### 19.2 Run (Mon 23 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes; LuciDin drove)

| Run | Start | What | Result |
|---|---|---|---|
| 1 | 17:13:28 | `PS2X_GS_CAPTURE` on | LuciDin had no control of the game; relaunched at his word (killed PID 31280; not traced: the script does not give the window focus, which may be all it was) |
| 2 | 17:15:01, window closed at about 160 s | the same; LuciDin pressed F9 five times | five captures (table below); gameplay draws as before (screenshots `C:\rs\recomp\shots\er142_r2_*`); no fault in the logs |

Captures, `E:\Claude\Project Ringsmith\captures\gs\` (game data, outside git; LuciDin's folder, 23 Nov 2026):

| # | File | VBlank tick | Scene | Ops (GIF packets / latches / MXCSR / local-to-host) | Op bytes |
|---|---|---|---|---|---|
| 0 | `gs_20261123_171518_0.er142gs` | 987 | in-game menu | 1,334 (1,317 / 5 / 11 / 1) | 431,388 |
| 1 | `gs_20261123_171536_1.er142gs` | 2,059 | in-game menu | 1,335 | 431,669 |
| 2 | `gs_20261123_171551_2.er142gs` | 2,962 | menu (another screen: Unconfirmed which) | 747 | 977,569 |
| 3 | `gs_20261123_171601_3.er142gs` | 3,550 | in-game menu | 1,332 | 431,584 |
| 4 | `gs_20261123_171619_4.er142gs` | 4,623 | **gameplay** (Waterfall Cavern corridor, HUD) | 3,284 (3,255 / 9 / 19 / 1) | 1,116,674 |

Each file is about 9 MB (two 4 MiB copies of local memory plus the ops). The gameplay frame spanned 11 VBlanks
(ticks 4,623 to 4,634) where ER-104 measured 4 to 5 per frame without the recorder; that the recording (the latch
holding the lock, the copies) slowed it is likely but **Unconfirmed** (not measured); it changes timing only, and the
replay does not depend on it.

### 19.3 Replay results (`er142_gs_replay`, the `game_build` RelWithDebInfo build)

| Capture | Replays | Ms per replay (min / median / max) | Latches (median) | End local memory | Presented frames |
|---|---|---|---|---|---|
| 4 (gameplay) | 5 | 70.4 / 75.4 / 80.7 | 44.2 ms (9) | `1cb6ae4e...247c` every time = live | 9 / 9 equal to live |
| 4 again, fresh process | 3 | 70.2 / 70.6 / 73.2 | 43.1 ms | = live | equal |
| 4, `PS2X_SPEEDUPS=0` | 3 | 72.7 / 73.0 / 73.7 | 43.3 ms | = live | equal |
| 4, `PS2X_SPEEDUPS=check` | 2 | 70.9 / 79.7 | 45.6 ms | = live | equal |
| 0 (menu) | 5 + 3 | medians 53.8 / 46.6 | 24-25 ms (5) | `30af66e6...45c0` = live | equal |
| 1, 2, 3 (menus) | 3 each | medians 53.0 / 33.5 / 47.0 | 24 / 15 / 19 ms | = live | equal |

So: the same capture replays to the same hash twice (and every time), the hash equals the live run's, and the time is
measured. The `PS2X_SPEEDUPS=0` row is also a second proof of ER-104's GS change (the inline rounding in bilinear
filtering): the original code gives the same local memory and frames on this gameplay frame. The replayed last
frame (`--dump-frame`, `C:\rs\recomp\work_er142\cap4_frame.png`) is the corridor of the 80 s screenshot.

Reading the times: the replay runs the whole frame's GS work on one thread; the latches are the presenter's work
(a 4 MiB copy and a display conversion each, about 4.9 ms per latch here), which in the game runs on the main thread,
so for rasteriser work (ER-143) compare the time without latches (about 30 ms on capture 4, near ER-104's 24 ms GS
share measured on the live game by sampling). Run-to-run spread is about 10% (no CPU pinning; other sessions were
running): compare medians of several replays, and alternate A and B.

### 19.4 How the next cards use it

- ER-143 (faster rasteriser): replay capture 4 (and the menus) before and after; the end hash must stay the live
  hash and every latch must match; the median time without latches is the gain.
- ER-141 (GS on its own thread): the recorder's op order is the GS lock order, which a queue must keep; the latch and
  local-to-host records are the sync points to honour.
- ER-139 (VU1 recompilation): PATH1 packets are recorded as the VU1 interpreter sent them; a capture of the same
  frame from a build with the recompiled VU1 should carry the same packets, a stronger check than the end image. A
  tool comparing two captures' op streams does not exist yet, and two live runs do not reach the same frame state by
  themselves (follow-up).
- New captures: `C:\rs\recomp\scripts\er142_run.ps1 -Pad -Mc1 C:\rs\captures\cards\p.ps2` (the capture folder is its
  default), then click into the window and press F9 in gameplay. A capture is tied to the GS struct layouts (the tool
  checks a fingerprint): a change to those structs needs new captures.

### 19.5 Files

| File | What |
|---|---|
| `patches/er142_gs_capture.patch` | the change (SHA-1 ee21782c...); working copy `C:\rs\recomp\patches\` |
| `tools/recomp/ER-142_gs_capture.md` | the change, usage and file format |
| `tools/recomp/build_gs_replay.bat` | builds `er142_gs_replay` |
| `C:\rs\recomp\work_er142\` | `pre\` (the files before the patch), `a\` / `b\` (patch base and result), `applytest\`, `scripts\` (the edit scripts), `build_er142.bat`, `baseline\` (the exe before ER-142), `cap4_frame.png` |
| `C:\rs\recomp\scripts\er142_run.ps1` | run script (`-Capture`, `-Frames`, `-At`) |
| `C:\rs\recomp\er142_build1.txt`, `er142_r1_*`, `er142_r2_*` | build and run logs |

### 19.6 Not verified / Unconfirmed

- Replay paths for native packed packets, native uploads, clears, resets and a non-empty local-to-host read were
  decoded but never met a live result (none occurred in the five frames). Correction (ER-177, 21.3): four of the
  five captures do hold a non-empty (128-byte) local-to-host read, which the replays matched.
- Multi-frame captures and `PS2X_GS_CAPTURE_AT` not run; one gameplay scene only (standing, one area).
- Run 1's missing control: not traced (relaunched at LuciDin's word).
- The slower gameplay frame while recording (19.2): cause not measured.
- That the recorder changes no result when off rests on reading the code (one atomic load and a branch per GS call);
  with it on, the live hashes equal the replays.
- `ps2x_tests` not run.

## 20. ER-178: PlayStation and Xbox controllers (Mon 23 Nov 2026)

Written by ER-178 (Opus 5.5, high), work Mon 23 Nov 2026 from 17:25 Eastern. Question: make LuciDin's PS4 pad (it
did nothing in the port) and his Xbox pad both drive the game, wired or Bluetooth, as a DualShock 2. **Short answer:
done. A fifteenth local patch, `patches/er178_native_pads.patch`, reads Sony pads through the Windows HID API and
Xbox pads through XInput; the pad pressed last drives pad 1, the keyboard always adds to it; the DualShock 2's
ANALOG button (PS / Guide), pressure bytes and both motors are emulated from what the game asks (`scePadSetMainMode`,
`scePadSetButtonInfo`, `scePadSetActAlign` / `scePadSetActDirect`). `PS2X_PAD=raylib` runs the old code.** Why the
PS4 pad did nothing before: the runtime read only raylib / GLFW gamepad 0 (`ps2_pad.cpp`), which was the Xbox pad
or a DualShock 4 only when GLFW mapped it (not traced further). Everything about the pad, the game's own pad code
and the options: `docs/controls.md`; the change: `tools/recomp/ER-178_native_pads.md`.

### 20.1 Run (Mon 23 Nov 2026, 19:48 Eastern; console hidden, muted, window on the secondary monitor, card 1 = `p.ps2`; LuciDin's yes; LuciDin drove)

| Run | What | Result |
|---|---|---|
| 1 (19:48:32, window closed by LuciDin at about 500 s) | DualShock 4 (2nd model, PID 09CC) on Bluetooth and an Xbox pad on XInput slot 0, both connected | both found (the DualShock 4 a few seconds after the start, by the 2 s scan); pad 1 followed the pad pressed (Xbox, then DualShock 4); the PS button switched the game to analog (`0x73`) and the game re-detected the pad (it set the actuator align again); one vibration burst sent and felt (small 1, large 25 fading to 0 over about 31 game frames, Bluetooth output report 0x11 with its CRC). LuciDin: "It all worked", but the burst lasts far longer than on a PS2: the game counts the fade in frames and the port runs at 12-15 FPS (left as it is, his word) |

A read-only HID probe (a scratch tool, not kept) confirmed the pad
opens read / write while Steam runs and sends full reports (id 0x11, 547 bytes) at once.

### 20.2 Files

| File | What |
|---|---|
| `patches/er178_native_pads.patch` | the change (SHA-1 79629ce5...); working copy `C:\rs\recomp\patches\` |
| `tools/recomp/ER-178_native_pads.md` | the change, file by file, and how to apply it |
| `docs/controls.md` | the game's pad code, the mapping, the options, what was tested |
| `C:\rs\recomp\work_er178\` | `a\` / `b\` (patch base and result), `chk\` (apply test) |
| `C:\rs\recomp\scripts\er178_run.ps1` | run script (pad on, `p.ps2` as card 1; `-Raylib`, `-StartAnalog`, `-AnalogTriggers`, `-StickAsDpad`, `-NoPad`) |
| `C:\rs\recomp\er178_build1.txt`, `er178_build2.txt`, `er178_r1_*` | build and run logs |

### 20.3 Not verified / Unconfirmed

- Not tested (LuciDin: assume they work, test if they become an issue): the DualShock 4 on USB, unplugging and
  re-plugging either pad, Guide as ANALOG, Xbox vibration, any DualSense, the USB adapter, several Sony pads,
  pressure mode, the EX options. The full list and the Unconfirmed readings: `docs/controls.md`, last section.
- `ps2x_tests` not run; the raylib path (`PS2X_PAD=raylib`) was not run (its code is unchanged).

## 21. ER-177: comparing two GS captures (Tue 24 Nov 2026)

Written by ER-177 (Opus 5.5, medium), work Tue 24 Nov 2026 from 12:15 Eastern. Question: a host-side tool that
diffs the op streams of two ER-142 captures (format 1) and names the first differing packet, GS register write or
VRAM region, with a summary mode for many frames, for ER-139's VU1 proofs and any GS speed-up. **Short answer:
done. `tools/recomp/er177_gs_diff.py` (Python, standard library) reads both files, compares the start state, pairs
the op records and compares end local memory; inside a GIF packet it walks the tags as `GS::processGIFPacket`
does and names the tag, loop, register (A+D target included) and both qword values. A capture against itself or a
byte copy gives 0 differences; copies with one byte changed by the tool's own `mutate` command are each named at
the right record and field.** Usage: `tools/recomp/ER-177_gs_diff.md`. No game run, no build, no patch change.

### 21.1 What it compares

| Part | How |
|---|---|
| Header | Format version and layout fingerprint (a different fingerprint is named per struct and flagged: the blobs are then not comparable); start tick, frames recorded, start MXCSR, the 20 privileged registers. The meta text (writer, local time) is printed by `info` only, never counted |
| Start state | Frontend (`FE01`) and backend (`CPU1`) blobs: first differing byte; start local memory: regions |
| Op stream | Records paired by index (after `--ignore` drops Mxcsr / Priv records); the first pair whose kind or payload differs is decoded on both sides; then up to `--max` more indices |
| End local memory | Regions of differing bytes (merged under 64 bytes apart) with GS page, block, word address and 16 bytes each side; the stored SHA-256 is rechecked |

`--ignore ticks` exists because two live runs of one frame start at different VBlank ticks (header tick,
`vsyncTick`, the tick in each Latch). `summary --frames` splits a stream into frames at Priv records that change
DISPFB1; a one-frame capture has none inside its stream (the swap ends it), so all five existing captures are one
frame. Multi-frame splitting is therefore untested on a real file (none exists).

### 21.2 Tests (the five ER-142 captures on `E:\Claude\Project Ringsmith\captures\gs\`; mutated copies in the session scratch folder, deleted after)

| Test | Result |
|---|---|
| `info` on all five | All parse; op counts equal section 19.2's table (1,334 / 1,335 / 747 / 1,332 / 3,284); every GIF packet walks to its last byte (1,344 / 1,346 / 1,423 / 1,346 / 3,418 tags); each stored end SHA-256 matches, and capture 4's and capture 0's equal 19.3's live hashes (`1cb6ae4e...247c`, `30af66e6...45c0`). About 0.3 s per file |
| Capture 4 against itself, and against a byte copy | IDENTICAL, exit 0; `summary --dirs` of the folder against itself: five IDENTICAL lines |
| Op 2000 (GIF packet), payload byte 60 XOR 0x10 | First difference at record 2000, packet offset 56 (qword 3), "tag 0 loop 2 reg 0 (A+D CLAMP_1)", B decodes it as A+D XYOFFSET_1, both qwords printed; end VRAM equal; exit 1 |
| Op 5, GIF tag bit 62 (NREG 1 to 5) | Named at tag 0 with both decodings (NREG=1 against NREG=5) and raw qwords |
| Op 5, GIF tag bit 30 (unused) | Named at tag 0, decodings equal, raw qwords differ, called out as a bit the frontend does not read |
| Op 7 (Mxcsr) byte 1 | `MXCSR: A 0x00007FB2 / B 0x00001FB2`; with `--ignore mxcsr`: IDENTICAL |
| Op 135 (first Latch), tick byte 0 | `VBlank tick: A 0x120F / B 0x120E`; with `--ignore ticks`: IDENTICAL |
| End local memory byte 0x123456 XOR 0xFF | One region, 0x123456, GS page 145, block 4660, `00` / `ff`; the stale stored SHA-256 of the copy is warned about |
| Start local memory byte 0x2000 | Start state DIFFERS, one region at 0x2000 (page 1, block 32) |
| Real pairs: menu captures 0 against 1, 0 against 3 | DIFFERENT as expected (different frames): start tick, DISPFB1 / DISPFB2 (0x1400 against 0x1446: the other buffer of the pair), both blobs, about 1.2 MB of local memory; first op difference record 0, an A+D FRAME_1 write (FBP 0x46 against 0); record counts differ (1,334 / 1,335), so the tool warns that later pairing is not aligned |

Two captures of the same frame from two separate live runs do not exist (two runs do not reach the same frame state
by themselves, 19.4); "same frame diffs to 0" was checked with the same file and a byte copy only.

### 21.3 A correction to section 19

ER-142 wrote that the captures held "one empty local-to-host read". They do not: captures 0, 1, 3 and 4 each have
one `ConsumeLocalToHost` record (op 3) that asked for 128 bytes and got 128, with digests that differ between
captures and are not the SHA-256 of 128 zero bytes (capture 2 has no such record). `er142_gs_replay` compares count
and digest with the live result, and section 19.3 reports no mismatch, so the non-empty local-to-host path has been
checked against live results. Noted in 19.6 and `ER-142_gs_capture.md`. What those 128 bytes are (which game code
reads GS memory back) is not traced.

### 21.4 Not verified / limits

- Two independent live captures of one frame (none exist); multi-frame captures (none exist); records other than
  GIF packets, latches, MXCSR and local-to-host in a real file (none exist; their field decoding follows the record
  table and `er142_gs_capture.cpp` but met no real data).
- Pairing is by index: after an inserted or dropped record only the first difference is exact (the tool says so).
- The GIF path (PATH1 / PATH2 / PATH3) of a packet is not in format 1, so the tool cannot say whether a differing
  packet came from VU1. A capture hook for it (a format-2 record kind carrying the path) is designed in
  `ER-177_gs_diff.md` and left as a follow-up; ER-177 did not touch `patches/`.
- VRAM regions are raw byte offsets in the CPU backend's linear local memory, not x / y in a buffer.

## 22. ER-200: graphical faults: the shake (written down) and mirrored sprites (fixed) (Tue 24 Nov 2026)

Written by ER-200 (Opus 5.5, high), work Tue 24 Nov 2026, 12:03 to about 15:00 Eastern. Question: fix the port's
graphical faults LuciDin has seen. **Short answer: the mirrored menu corners are fixed (sixteenth local patch
`patches/er200_sprite_flip.patch`, `tools/recomp/ER-200_sprite_flip.md`; LuciDin: "Corners look right now, borders
are in place"). The shake was traced and partly fixed on the movies, then reverted in full at LuciDin's word (it
still shakes on menus, logos and some gameplay, and speed and sound come first); its findings and the draft change
are kept for a later card. The rest of the list was not started.**

### 22.1 The agreed list (LuciDin, about 12:20 Eastern)

1. Subtle shake on logos and movies (ER-135). 2. 2D UI off vs PCSX2: letters too far apart, UI shifted / misplaced,
blurry / jagged, wrong colours / alpha (ER-129); during run 6 LuciDin added that the borders of various elements look
like the same top-right corner repeated with no translation or rotation. 3. Flicker at the start of the opening
cutscene (ER-127). Not a fault: the "thin black edges" of ER-030 are the other way round, the port fills the window
edge to edge where PCSX2 shows borders, and LuciDin likes it.

### 22.2 The shake: what was found (all reverted; nothing of it is in the build)

- **The movies' two field buffers sit half a line apart; ER-058's presenter shows them at the same height.** The
  movie player (16.1) draws a picture's even lines into FBP 0 and its odd lines into FBP 0x46, and its VBlank
  handler shows FBP 0 in field 0 (CSR.FIELD 0) and FBP 0x46 in field 1. ER-058's presenter line-doubles whichever
  buffer is on display at the same output rows, so the odd lines show one output row too high: the picture moves a
  row whenever the buffer changes. A pixel column across consecutive presented frames of the Agetec movie shows it:
  with the odd field put one row lower, picture lines 210-214 interleave cleanly (1, 34, 140, 219, 226); with
  ER-058's presenter the odd field's edge sits a row above the even field's.
- **The buffer on display changes every 2 to 4 fields, not every field.** In the captures a new picture arrives
  every 2 or 4 fields (capture runs only, so the recorder may slow it: Unconfirmed); the player shows FBP 0 for one
  field, then keeps FBP 0x46 up until the next picture. So "the current field" is the wrong key for a shift; "the
  field the buffer was put on display in" is the right one.
- **A draft presenter rule fixed the movies and nothing else** (draft in `C:\rs\recomp\work_er200\patch_draft\`,
  edit script modes `field` + `lock`): each circuit remembers, at every VBlank, the field in which each DISPFB value
  was put on display; only when the last 4 to 8 swaps are exactly two buffers each locked to its own field (the
  movie pattern) is the field-1 buffer shown one row lower; everything else keeps plain line doubling. Proof: ER-142's
  five gameplay / menu captures and the FromSoftware logo capture replayed to their live presented frames exactly
  (no change there); the movies changed only on their odd-field frames. LuciDin (run 11): Agetec stable, FMV stable.
  A first version without the lock (shift by the field each buffer was put up in, on every screen) made the save menu
  "very shaky" (run 6): menus and gameplay swap whenever a frame is done, after 4 or 5 fields in the port, so that
  field flips at random while their content does not depend on the field.
- **The FromSoftware logo's two buffers are pixel-identical** (it swaps every 2 fields at a constant parity; libgraph's
  half-line offset changes nothing for its nearest-sampled sprite), so its presented frames do not move in the
  replays: whatever shakes there is not in the presented pixels. Unconfirmed: what LuciDin still sees there.
- **VSync** (LuciDin's idea, relayed by DISP-05): a draft switch `PS2X_VSYNC=1|2` (window swapped in step with the
  monitor, with or without the 60 FPS limiter; the runtime calls `SetTargetFPS(60)` without VSync). Runs 9 and 10
  (ER-058 presenter + VSync, secondary monitor at 60 Hz, then 144 Hz): movies shook, everything else stable, the
  same at both rates; run 11 (draft rule, no VSync): menus, logos and gameplay shook; run 12 (draft rule + VSync):
  shakes in the main menu, the opening logos and some gameplay. So VSync did not settle it either way.
- **The HLE `sceGsSyncV` returns the opposite field to the shipped code** (confirmed by reading both): the shipped
  `sceGsSyncV` (0x001CEBE8) waits for the VBlank and, in interlaced mode, returns CSR.FIELD
  (`ld 0x12001000; dsrl 13; andi 1`); the runtime's `EeScheduler::completeVSync` returns `(tick - 1) & 1` while
  CSR.FIELD is `tick & 1` at that point. The game feeds the result to libgraph's `sceGsSetHalfOffset` (0x001CFAD8:
  OFY + 8 when set) in `func_00104378` (halfoff = !field), so the half-line offset goes to the buffer shown in the
  other field. A one-line fix was in the draft (mode `syncv`); reverted with the rest, untested on its own.
- LuciDin: something started the shaking a few cards ago (it was mild before). Not traced: which card. Candidates to
  bisect with ER-142 captures and LuciDin's eye: ER-104 (speed), ER-142 (capture), ER-178 (pads), ER-036 (opcodes).

### 22.3 Mirrored sprites: cause and fix

`GSCpuBackend::DrawSprite` sorted a sprite's corners (x0 > x1 or y0 > y1 swapped) but kept u0 / v0 at the new
left / top edge. On the GS each sprite vertex has its own texture coordinate, so a sprite given right to left is
drawn mirrored; the game's menu boxes draw their right-hand corner and edge pieces that way. The fix swaps the
texture ends with the corners (details: `tools/recomp/ER-200_sprite_flip.md`).

Proof (`er142_gs_replay`, ER-142's five captures of Mon 23 Nov): with the fix, captures 0, 1, 3 (menus) and 4
(gameplay) replay to their live end VRAM and every presented frame; capture 2 (the pause menu: Cain Morgan's status,
Waterfall Cavern) differs only in the back buffer it draws (FBP 0x46, about 32,000 pixels, all around the box
frames): every corner piece now faces its corner and the right-hand borders sit on the box edges instead of through
the text ("73" had a line through it). With `PS2X_SPRITE_FLIP=0` all five equal the live run. Images:
`C:\rs\recomp\work_er200\vr_compare.png`, `vr_zoom.png`. LuciDin on screen (run 13): "Corners look right now,
borders are in place".

### 22.4 Runs (Tue 24 Nov 2026; console hidden, muted, window on the secondary monitor; scripted runs at LuciDin's yes, driven runs each confirmed by him first)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1-3 | 12:27, 12:28, 12:28 | before ER-200 | scripted, no pad: GS captures of the Agetec movie, FromSoftware logo, opening FMV (40 frames each, `PS2X_GS_CAPTURE_AT` 600 / 1050 / 2100) | baseline captures |
| 4, 5 | 12:41, 12:42 | draft (field rule, no lock) + sceGsSyncV fix | scripted captures (format 2, display fields recorded) | replay = live 3 / 3; movie buffers get field 0 / 1 as expected |
| 6 | 12:46 | same | LuciDin drove | Agetec stable; save menu "very shaky" (worse than before); the border-corner remark |
| 7 | about 12:50 | same | LuciDin, to capture the save menu | froze on the Agetec movie after Start (ER-030's known freeze after a skip); killed at LuciDin's word |
| 8 | about 13:05 | same | meant as a VSync test; my run script dropped the switches | invalid (same as run 6) |
| 9, 10 | about 13:15, 13:30 | + VSync switch | ER-058 presenter + VSync, monitor at 60 Hz, then 144 Hz | movies shook, the rest stable, at both rates |
| 11 | about 14:00 | draft with the field lock | default settings | Agetec and FMV stable; main menu, save menu, logos, gameplay shook |
| 12 | about 14:10 | same | + VSync | shakes in the main menu, opening logos, some gameplay; LuciDin parked the shake and asked to revert all of it |
| 13 | about 14:40 | before ER-200 + the sprite fix only | LuciDin drove | corners and borders right |

No F9 capture was taken in runs 6-12 (not traced; F9 needs the window focused). Shots `C:\rs\recomp\shots\er200_r*`,
logs `C:\rs\recomp\er200_r*_*.txt`, captures `E:\Claude\Project Ringsmith\captures\gs\er200\` (`base_*`, `fix_*`).

### 22.5 Files (outside git)

| File | What |
|---|---|
| `patches/er200_sprite_flip.patch` | the fix (SHA-1 a218291f...); working copy `C:\rs\recomp\patches\` |
| `C:\rs\recomp\work_er200\pre\` | the runtime files before ER-200 (the build tree is back to these, plus the sprite fix) |
| `C:\rs\recomp\work_er200\patch_draft\er200_all_draft.diff` | the reverted shake draft, all of it (sceGsSyncV, field rule with the field lock, capture format 2 with display fields, replay `--dump-frames` and format-1 emulation, `PS2X_VSYNC`); the files themselves in `work_er200\b\` |
| `C:\rs\recomp\work_er200\scripts\` | `er200_edits.py` (modes `syncv`, `field`, `vsync`, `lock`, `spriteflip`), `er200_ops.py` (lists a capture's DISPFB / latch records), `er200_steady.py` / `er200_subrow.py` (frame-shift measures; the sub-row one saturates on fades and is not reliable) |
| `C:\rs\recomp\scripts\er200_run.ps1` | run script (`er142_run.ps1` plus `-Vsync`, `-OldField`, `-OldSyncV`, which only act on the draft build) |

### 22.6 Not verified / left open

- The sprite rule (22.3) is from the GS's sprite definition, not a hardware test or PCSX2's source; only the pause
  menu was proven by replay, the save / Load and title boxes by eye.
- Gameplay and the title with the sprite fix: unchanged in the replays (ER-142's gameplay capture equal to live);
  not checked by eye (LuciDin looked at the menus in run 13).
- Left open from the list: the shake (22.2); letters too far apart, blurry / jagged UI, wrong colours / alpha (whether
  the sprite fix changed any of them was not checked); the cutscene flicker (ER-127, not started).
- ER-030's freeze after Start in a movie happened again (run 7): still not traced.
- `ps2x_tests` not run.

## 23. ER-141: the GS on its own host thread (Tue 24 Nov 2026)

Written by ER-141 (Opus 5.5, high), work Tue 24 Nov 2026 from 15:09 Eastern. Question: move the CPU GS backend's
work onto its own host thread with an MTGS-style queue (as PCSX2 does), so that a frame costs about
max(EE + VU1, GS) instead of their sum, without changing anything the guest can see. **Short answer: done and proven
As-Shipped. A seventeenth local patch, `patches/er141_gs_thread.patch` (default on, `PS2X_GS_THREAD=0` = the
original single-thread path, `check` = proof mode), runs the raster backend on a `GsThread` fed by a 32 MiB command
ring. Every existing capture replays to the same VRAM hash and presented frames with the thread off, on and in check
mode; two captures recorded live with the thread on replay through the original single-thread path to their live
results; check mode compared 8,400 live presented frames and full GS states with a synchronous shadow GS: presented
frames, GS memory and every returned value always equal; the backend's state bytes differed only in struct padding
(5 times, at boot). Speed: gameplay 8.8 -> 10.0 FPS in the cave corridor (107 -> 95 ms of game-thread work per frame), 6.0 ->
7.0 on the beach (163 -> 134 ms), 15 -> 20 FPS in the save room (55 -> 41 ms). The game thread is now almost all VU1
interpreter (86% of its samples): the frame is bounded by EE + VU1, which ER-139 addresses.** The change:
`tools/recomp/ER-141_gs_thread.md`.

### 23.1 Where the cut is, and the sync points

The GS frontend (`GS`, `gs/gs_frontend.cpp`) stays on the calling thread (`GameThread`, the presenter, the replay
tool): GIF parsing, GS registers and vertex queue, SIGNAL / FINISH / LABEL (CSR and SIGLBLID set at once, as before),
the privileged registers written by A+D, the preferred display source, the ER-142 capture hook. Only the calls into
the raster backend move to the GS thread, in ring order = state-lock order = the order the single-thread path called
them in, each carrying the caller's MXCSR control bits (PATH1 drawing runs in the VU1 interpreter's
round-toward-zero; the backend object has 40 MXCSR-dependent SSE conversions and no x87 instruction, checked with
`dumpbin /disasm`).

| Guest- or presenter-visible point | Code | With the thread on |
|---|---|---|
| Local-to-host (StoreImage) | HLE `sceGsExecStoreImage` (`Kernel/Stubs/GS.cpp`) -> TRXDIR = 1 via GIF DMA -> `GS::consumeLocalToHostBytes` | transfer queued in order; `consumeLocalToHostBytes` drains, then reads as before (no other local-to-host path exists: no GIF FIFO read in `ps2_memory.cpp`) |
| `GS::ReadVram` | frontend (no caller) | drains |
| Clear results | HLE `sceGsSwapDBuff` -> `clearFramebufferContext` (result ignored by the HLE, recorded by ER-142); `clearActiveFramebuffer` | answered from the context (`GSCpuBackend::PredictClearFramebuffer`, the test `ClearFramebuffer` itself now uses); the GS thread checks every answer (0 wrong in every run) |
| Presenter latch | `GS::latchHostPresentationFrame` (main thread, `ps2_runtime.cpp`) | request built and VRAM snapshot queued under the state lock (same stream point); the presenter waits for it and converts as before |
| GS reset | HLE `sceGsResetGraph` -> `resetBackendState`; `GS::reset` | queued, in order |
| CSR, IMR, SIGLBLID, DISPFB / DISPLAY / PMODE / SMODE2 / BGCOLOR | `ps2_memory.cpp` (`gsRegPtr`, `writeCsrHalf` / `writeCsrFull`), `EeScheduler.cpp` (FIELD, VBlank, `vsyncTick`), the frontend | not touched by the backend: no wait |
| FINISH | frontend | `Flush` / `Sync(Finish)` queued (no-ops in the CPU backend), CSR.FINISH set at once as before; VRAM is only visible through readbacks, which wait |
| ER-142 capture start / end, replay load | `er142SaveState` / `er142LoadState` | drain |
| Debug VRAM snapshot; backend swap / re-init | `snapshotVRAM`; `setRasterBackend`, `init` | drain; thread ended and restarted |

Not exact, debug only: the debug panel's transfer progress (`getDebugSnapshot`, debug history) is read without
draining. Fallbacks to synchronous: uploads over 8 MiB (none seen), backends other than the CPU one. Nothing
guest-visible was found that cannot be made exact. Host timing changes (the point of the card): with guest VBlank
following host time (ER-029), a frame now spans fewer VBlanks, as with any speed-up (ER-104).

### 23.2 Proofs

| Proof | Result |
|---|---|
| `er142_gs_replay`, the 5 ER-142 captures + ER-200's 3 movie / logo captures (format 1), `PS2X_GS_THREAD` = 0 / 1 / check, `PS2X_SPRITE_FLIP` = 1 / 0, 3 replays each | end VRAM SHA-256 equal to the pre-ER-141 tool's in all 48 cases (equal to live everywhere except capture 2 with the sprite fix, as ER-200 found: same hash as before); a SHA-256 over every presented frame's digest is equal across the three modes for every capture; latch mismatches 0 |
| Check mode in the replays | 645 presented frames, 672 full compares (local memory + backend state), 12 returned values: 0 mismatches |
| Live captures with the thread on (run 6, gameplay corridor and beach: `E:\Claude\Project Ringsmith\captures\gs\er141\gs_20261124_162033_0`, `_162129_1`) | replayed with the thread **off** (the original path): end VRAM, all 11 presented frames and both local-to-host reads equal to the live (threaded) results; also equal with the thread on and in check mode; `er177_gs_diff.py info`: both parse, stored SHA-256 matches |
| Check mode live (run 4: boot, CONTINUE, gameplay walking, camera, pause menu, 100 s; run 5: boot, logos, movies, 75 s) | 5,400 + 3,000 compares of presented frames (pixels and metadata) and local memory, 266 local-to-host reads, every clear answer: 0 mismatches. Backend-state blobs differed 5 times, all at boot: in run 5, classified field by field, **in struct padding only** (bytes 6, 7 and 25 of `GSTransferCommand`, the padding after `spsm` and after `trxpos.dir`); the 3 in run 4 came before that classification existed (same point, same kind: padding is the likely reading, **Unconfirmed**) where the game resets the GS: the backend resets its transfer structs by assigning a temporary, whose padding bytes come from the executing thread's stack. No code reads padding; the check now compares the fields and counts padding-only differences separately |
| Thread on, by eye (run 6) | LuciDin: "Looked the same" (shake, flicker, UI unchanged) |

"New captures with the thread on and off diff to 0 with `er177_gs_diff.py`" was replaced by the stronger
cross-replay above: two live runs never reach the same frame state (spike 19.4, 21.2), so two live captures of one
frame cannot be made; a capture made live with the thread on and replayed with the thread off compares the threaded
GS and the original GS on identical input. Padding note for ER-177: the backend-state blob of a capture holds struct
padding as raw bytes, so two captures' start states can differ there without any field differing (single-threaded
too).

### 23.3 Speed (runs 1-3; temporary counters as ER-104's, removed before the final build)

Game-thread busy time per frame = (wall time - time in `EeScheduler::waitForEvent`) / frames, frames = DISPFB1
changes at VBlanks (ER-104's measure; `work_er141\scripts\er141_stats.h`, `er141_fps.py`). Same save (`p.ps2`), the
same route by LuciDin each run: the save room, the cave corridor standing still, the beach.

| Scene | Thread off (run 1) | Thread on (run 2) | GS thread work per frame (run 2) |
|---|---|---|---|
| Save room (pillar) | 15.0 FPS, 55 ms | 20.0 FPS, 41 ms | 31 ms |
| Cave corridor, standing | 8.8 FPS, 107 ms | 10.0 FPS, 95 ms | 57 ms |
| Beach | 6.0 FPS, 163 ms | 7.0 FPS, 134 ms | 85 ms |

The GS-thread figure counts its short spin before each sleep as busy, so it overstates the work. The profile (run 3,
ER-104's sampler on `GameThread` and `GsThread` for 30 s in the corridor, thread on) shows it: `GsThread` sleeps 74%
of its samples (about 26 ms of real backend work per frame); `GameThread` spends 86% of its samples in the VU1
interpreter (`commitReadyPipelines` alone 20%), 1.5% writing the ring, 2.5% waiting at the per-frame StoreImage drain
(`sceGsExecStoreImage`, a real sync point: the game reads 128 bytes of GS memory back every frame), 6% guest idle;
wake-up calls about 0.1%. So the frame now costs about max(EE + VU1, GS) as intended, and EE + VU1 is the larger
side in all three scenes. Offline the thread costs nothing: capture 4 replays in 73 ms median with the thread off and
on alike.

These scenes are heavier than ER-104's (its 65 ms frame was another spot of Waterfall Cavern); run 1's corridor
(107 ms) and beach (163 ms) are the baseline here, with the thread off in the same build.

### 23.4 Runs (Tue 24 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each; LuciDin drove except run 5)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1 | 15:53:18 | patch + temporary counters, `PS2X_GS_THREAD=0` | save room, corridor, beach | baseline (23.3); closed by LuciDin at 110 s |
| 2 | 15:55:48 | same, thread on | the same route | 23.3; no fault |
| 3 | 15:59:22 | same, thread on | corridor standing; sampler attached 16:00:19 for 30 s | profile (23.3) |
| 4 | 16:02:59 | final, `check` | boot, gameplay walking, camera, pause menu | frames, memory, values: 0 mismatches; 3 backend-state byte differences at boot (not classified then) |
| 5 | 16:16:54 | final (field-wise check), `check`, scripted, no pad | boot, logos, movies, 75 s | 0 mismatches, 2 padding-only (bytes named) |
| 6 | 16:19:01 | final, thread on, capture on | corridor and beach F9 (the pause-menu F9 did not record: not traced) | 2 captures, cross-replays equal (23.2); "Looked the same" |

Logs `C:\rs\recomp\er141_r*_stdout.txt` / `_stderr.txt`, shots `C:\rs\recomp\shots\er141_r*`, sampler output
`C:\rs\recomp\work_er141\logs\r3_samples.txt`, replay logs `work_er141\logs\replay_*`, builds `work_er141\logs\build*`.

### 23.5 Files

| File | What |
|---|---|
| `patches/er141_gs_thread.patch` | the change (SHA-1 in `patches/README.md`); working copy `C:\rs\recomp\patches\` |
| `tools/recomp/ER-141_gs_thread.md` | the change, the switches, the sync points |
| `C:\rs\recomp\work_er141\` | `pre\` (files before ER-141, the exes before), `a\` / `b\` (patch base and result), `applytest\`, `final\` (final exe + PDB), `scripts\` (`make_patch.sh`, `replay_all.sh`, `er141_diag.py` + `er141_stats.h` (temporary counters), `er141_fps.py`, `eol.py`, `crlf.py`), `logs\` |
| `C:\rs\recomp\scripts\er141_run.ps1` | run script (`er142_run.ps1` plus `-GsThread`, `-Stats`; capture off unless `-Capture`) |

### 23.6 Not verified / Unconfirmed / left open

- The pause-menu F9 in run 6 wrote no capture (not traced; F9 needs the window focused, spike 22.4); menus are covered
  by ER-142's captures 0-3 (replays) and run 4 (check mode).
- Speed was measured in one save, three spots, one run per mode (no in-run alternation as ER-104 had); FPS steps by
  60/n. The cutscene and movies were not timed.
- Why these spots cost 107 / 163 ms where ER-104 measured 65 ms elsewhere: not traced (the profile says VU1).
- The GS thread spins up to 1,024 `pause` instructions before sleeping (about 7,000 sleeps a second in gameplay):
  some CPU time, no throughput loss seen (separate cores). Tuned by ER-231 (section 24): 128 pauses and a
  batched wake, same FPS, 16-22% less process CPU.
- ER-219 (shake) and ER-220 (2D UI): the presented frames are identical with the thread on (replays, check mode), and
  LuciDin saw no difference, so threading does not change them.
- `ps2x_tests` not run.

## 24. ER-231: tuning the GS thread's wait / wake, and the StoreImage drain (Wed 25 Nov 2026)

Written by ER-231 (Opus 5.5, medium). Work ran Wed 25 Nov 2026 from 02:14 Eastern, paused 04:06 to 11:42. Question:
ER-141's GS thread (section 23) spun up to 1,024 `pause` instructions before each sleep and was woken on every ring
commit (about 7,000 sleeps a second in gameplay, the spin counted as CPU). Lower its CPU use without losing FPS or
changing anything the guest sees, and measure the per-frame StoreImage drain. **Short answer: done. The worker now
spins 128 pauses (about 4 us) and a sleeping worker is woken only once 16 KiB are queued, at a VBlank-tick record,
or when a thread waits for it. FPS is unchanged in the save room, the cave corridor, the beach and the NEWGAME
cutscene. The process uses 16-22% less CPU (cave corridor 1,516 -> 1,182 ms of CPU per second), the GS thread
40-60% less, and the GS thread sleeps 4-8 times less often. Every capture still replays to the same end VRAM and
presented frames with the thread off, on and in check mode, and live check mode shows 0 mismatches.** The revised
patch is `patches/er141_gs_thread.patch` (same patch number 17, now with ER-231's tuning;
`tools/recomp/ER-141_gs_thread.md`).

### 24.1 The change (in `er141_gs_thread.cpp` / `.h` only)

| Part | ER-141 | ER-231 |
|---|---|---|
| Worker spin before sleeping | 1,024 pauses (about 32 us: one pause measured 31 ns on the i7-14700K) | `kWorkerSpin` = 128 pauses (about 4 us) |
| Waking a sleeping worker | on every commit | `commit` notifies only when 16 KiB (`kWakeBytes`) are queued or the record is a VBlank tick; the worker sleeps until queued >= 16 KiB, a tick wake, a waiter's kick, or quit |
| Waiters (`waitConsumed`: StoreImage and every readback, the presenter's latch, lag and space waits) | spin 1,024, then block | first set `m_kick`, then wake the worker if it sleeps (store the request, then read the sleeping flag; the worker stores the flag, then reads the request, so one always sees the other); then spin and block as before |

What runs on the GS thread, its order and its MXCSR records are unchanged; only *when* the worker starts on queued
records changes. Every point where the guest or the presenter reads GS results still waits for everything queued
before it (23.1). The batching therefore cannot change a result, only host timing. The worst case is that a sleeping
worker starts up to 16 KiB later, and any wait starts it at once. The kick is cleared when the worker wakes; it
then runs until the ring is empty, which covers every waiter's position. A stale kick only causes one early wake.

### 24.2 How it was measured

Temporary counters (`C:\rs\recomp\work_er231\scripts\er231_stats.h`, inserted and removed by `er231_diag.py`; not in
the final build, checked: no `ER231D` string in either exe). Once a second they print ER-141's frame figures (frames =
DISPFB1 changes at VBlanks, game-thread busy ms per frame = (wall - guest idle) / frames), CPU time (user + kernel)
of the process, the `GameThread` and the `GsThread` (`GetProcessTimes` / `GetThreadTimes`), the GS thread's sleeps,
and the StoreImage drain (count, waits over 2 us, ms). For an in-run A/B, the spin and wake size were switched every
10 s from `PS2X_ER231_VARIANTS`, so every setting sees the same scene, interleaved; the first second after a switch
is dropped. Medians per setting: `work_er231\scripts\er231_fps.py`.

### 24.3 Results (live; medians of 1 s samples; LuciDin drove)

Thread off (run 1d, NEWGAME): the opening story ran at 57.9 FPS (17.3 ms of game-thread work per frame, process
1,124 ms of CPU per second), the in-game cutscene at **4.9 FPS (196 ms per frame)**, process 1,049 ms/s. These are
the first cutscene timings (ER-104 and ER-141 never timed it). With the thread on the opening story holds 59.9 FPS
(run 2).

In-game NEWGAME cutscene, thread on, five settings interleaved (run 2, 72-77 samples each):

| Spin : wake bytes | FPS | ms per frame | Process CPU ms/s | GameThread CPU ms/s | GsThread CPU ms/s | GS sleeps/s | StoreImage wait ms per frame |
|---|---|---|---|---|---|---|---|
| 1024 : 0 (ER-141) | 6.9 | 139.3 | 1,715 | 880 | 728 | 4,051 | 8.98 |
| 128 : 0 | 6.6 | 145.9 | 1,546 | 875 | 584 | 6,719 | 7.23 |
| 1024 : 16 KiB | 6.9 | 138.8 | 1,525 | 876 | 565 | 739 | 3.12 |
| **128 : 16 KiB (chosen)** | 6.9 | 137.8 | **1,448** | 870 | **511** | 947 | **2.94** |
| 32 : 64 KiB | 7.0 | 133.5 | 1,473 | 872 | 546 | 313 | 5.14 |

Gameplay, chosen against ER-141's setting (runs 3 and 4, `p.ps2`):

| Scene | Samples (ER-141 / ER-231) | FPS | ms per frame | Process CPU ms/s | GsThread CPU ms/s | GS sleeps/s | StoreImage wait ms per frame |
|---|---|---|---|---|---|---|---|
| Save room, standing (run 4; 128 : 4 KiB also: 20.0 FPS, 1,225 ms/s) | 33 / 36 | 20.0 / 20.0 | 39.0 / 38.6 | 1,499 / 1,203 | 626 / 374 | 4,744 / 402 | 2.53 / 2.57 |
| Cave corridor, standing (run 3, two stays) | 51 / 48 | 10.0 / 10.0 | 88.2 / 87.2 | 1,516 / 1,182 | 656 / 266 | 6,390 / 1,118 | 2.53 / 2.73 |
| Beach (run 3) | 11 / 15 | 7.2 / 7.1 | 137.0 / 132.0 | 1,693 / 1,272 | 661 / 252 | 6,021 / 2,317 | 2.57 / 2.59 |

A shorter spin alone (128 : 0) makes the worker sleep more often and costs FPS in the cutscene. The batched wake is
what saves CPU. 128 : 16 KiB had the lowest process CPU with no FPS loss in any scene (the save room, the lightest
scene and the one where the GS side comes closest to the frame time, holds 20.0 FPS). The game thread is still the
bound (about 870 ms of CPU a second in the cutscene, mostly VU1, section 23.3), so ER-139 remains the speed lever.

### 24.4 The StoreImage drain

The game reads GS memory back once per frame (HLE `sceGsExecStoreImage`, one call per frame in every scene measured;
ER-141's profile: 128 bytes). `GS::consumeLocalToHostBytes` must wait until the GS thread has executed everything
queued before it, then copies the bytes. After tuning it costs about 2.5-2.9 ms per frame: about 3% of the corridor
frame (87 ms) and 2% of the cutscene frame (138 ms), in line with ER-141's 2.5% sampler figure. In the cutscene the
batched wake cut it from 9.0 to 2.9 ms. Why the wake-every-commit setting waited longer there is not traced
(**Unconfirmed** reading: the worker was often between sleep and wake at the drain).

Can it be cut without changing results? Only by not waiting for queued work that cannot touch the bytes read. That
needs an exact per-command test of which local-memory pages each queued draw, transfer, clear or CLUT load may
write (including texture-cache and page-swizzle effects), checked against the StoreImage source rectangle, with the
read done in stream order on the GS thread. That is a new dependency tracker with its own proof burden, for at
most about 3% of a frame, while the game thread is bound by VU1. **Not changed.** If done later, the checks are the
same as here: check mode compares every local-to-host read with the shadow GS.

### 24.5 Proofs

| Proof | Result |
|---|---|
| `er142_gs_replay` (final build), the 10 format-1 captures (ER-142's 5, ER-200's 3, ER-141's 2 recorded live with the thread on), `PS2X_GS_THREAD` = 0 / 1 / check x `PS2X_SPRITE_FLIP` = 1 / 0, 3 replays each | per capture one end-VRAM SHA-256 and one presented-frames digest across all 3 replays and all 3 modes, equal to ER-141's final tool for the 8 older captures (all 6 settings); ER-141's 2 captures equal their live results; capture 2 with the sprite fix differs from its live hash as before (ER-200, 23.2); check mode 0 mismatches, no `CHECK MISMATCH` line |
| Replays with the diagnostic build at extreme settings (0 : 16 MiB, 128 : 16 KiB, 1024 : 0; check at 128 : 64 KiB) | the same hashes, no hang (a 16 MiB wake size leaves the worker asleep until a drain or a tick kicks it) |
| Live check mode, final build (run 5) | boot, opening FMV, save room, corridor with camera turns, pause menu, 210 s: 9,600 compares of local memory and backend state, 8,704 presented frames, 896 returned values (StoreImage reads, clears), 0 mismatches; 3 padding-only differences (bytes 6, 7, 25 of `GSTransferCommand`, as in 23.2) |
| `PS2X_GS_THREAD=0` | still the original single-thread path (run 1d live, the thread-off replays) |

### 24.6 Runs (Wed 25 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each; LuciDin drove; run tables per handoff item 7)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1, 1b, 1c | 12:04, 12:07, 12:08 | counters, thread off | restarted at LuciDin's word; 1b froze in the opening FMV with the thread off (the known ER-136 freeze; not chased, at LuciDin's word) | none |
| 1d | 12:09:36 | counters, thread off | NEWGAME: opening story, in-game cutscene | baseline (24.3); LuciDin: the opening story ran smoothly, the in-game cutscene is very slow |
| 2 | 12:22:12 | counters, on, 5 settings | NEWGAME cutscene | 24.3 |
| 3 | 12:52:33 | counters, on, chosen vs ER-141 | save room, corridor (two stays), beach | 24.3 |
| 4 | 12:58:10 | counters, on, 3 settings | save room standing 2 min | 24.3 |
| 5 | 13:34:27 | final, `check` | boot, save room, corridor, camera, pause menu | 0 mismatches in 9,600 compares (24.5) |

Logs `C:\rs\recomp\er231_r*_stdout.txt` / `_stderr.txt`, shots `C:\rs\recomp\shots\er231_r*`, replay logs
`C:\rs\recomp\work_er231\logs\replay_*` and `sum_*`, builds `work_er231\logs\build*`.

### 24.7 Files

| File | What |
|---|---|
| `patches/er141_gs_thread.patch` | revised (ER-141 + ER-231; SHA-1 in `patches/README.md`); working copy `C:\rs\recomp\patches\`; forward-applies to the pre-ER-141 files giving `game_build`'s, reverse-applies on `game_build` |
| `tools/recomp/ER-141_gs_thread.md` | the wait / wake section added |
| `C:\rs\recomp\work_er231\` | `pre\` (files before ER-231), `a\` / `b\` (patch base and result), `applytest\`, `scripts\` (`er231_stats.h`, `er231_diag.py`, `er231_fps.py`, `replay_all.sh`, `make_patch.sh`, `pause_cal.cpp`), `logs\`, `PAUSED.md` |
| `C:\rs\recomp\scripts\er231_run.ps1` | run script (`er141_run.ps1` plus `-Variants`, `-Period`) |

### 24.8 Not verified / Unconfirmed / left open

- No new thread-off gameplay run: the gameplay thread-off figures stay ER-141's (23.3; corridor 107 ms, beach 163 ms).
  The thread-off baseline here is the opening story and the cutscene (run 1d).
- One run per comparison, one save, one machine. The interleaved A/B removes scene drift but not run-to-run
  variance. FPS steps by 60/n.
- The spin and wake values are tuned for this CPU (31 ns per pause). Another CPU's pause length changes the spin's
  duration (Skylake-era pauses are several times longer, Unconfirmed here); the wake size does not depend on it.
- Why wake-every-commit made the cutscene's StoreImage wait 9 ms: Unconfirmed (24.4).
- The ER-136 opening-FMV freeze recurred once with the thread off (run 1b); not traced (ER-136's card).
- `ps2x_tests` not run.

## 25. ER-143: a faster CPU rasteriser with the same output (Wed 25 Nov 2026)

Written by ER-143 (Opus 5.5, high), work Wed 25 Nov 2026 from 13:56 Eastern. Question: make the CPU GS backend's
rasteriser faster without changing a single output bit (span setup instead of a per-pixel `WritePixel`, a decoded
texel cache, band-parallel workers if they pay; each idea measured on its own), the original path kept selectable,
with a check mode. **Short answer: done and proven As-Shipped. An eighteenth local patch, `patches/er143_gs_raster.patch`
(default on, `PS2X_GS_RASTER=0` = the original per-pixel code, `check` = the two compared live through ER-141's
shadow backend), draws triangles and sprites with per-primitive setup, inlined swizzled access, a decoded CLUT, a
four-channel SSE bilinear filter and a deferred texture-page copy. Drawing a captured frame takes 1.4-1.6x less time in
gameplay and menus, 1.7x less in the movies, 1.3x less on the FromSoftware logo. Live, the GS thread's work per frame
drops 1.4-1.5x (cave corridor 28.7 -> 18.9 ms, beach 38.6 -> 27.1 ms, NEWGAME cutscene 85.5 -> 56.9 ms). FPS is
unchanged except in the cutscene's heavier part (7.0 -> 7.2), because the game thread (VU1) is still the bound; there
the game thread's per-frame StoreImage wait falls from 11.0 to 1.9 ms. Every capture replays to the same end VRAM and
presented frames in all 14 settings, and live check mode shows 0 mismatches.** The change:
`tools/recomp/ER-143_gs_raster.md`.

### 25.1 Where the time went (replay profile, before)

ER-104's sampler on the replay tool's GS thread (`PS2X_GS_THREAD=1`; capture 4 replayed 150 times, ER-200's movie
capture 12 times): in gameplay `DrawTriangle` is 78% of the backend's busy time, and inside it `SampleTexture` (bilinear,
T8 with a CT32 CLUT: four texel reads, `LookupCLUT`, `lerpChannel` per channel) about 52%, `WritePixel` 20%; in the
movie (CT32 sprites, bilinear) `DrawSprite` is 92%, `SampleTexture` 69%. memcpy (the texture page cache's 8 KiB
recopy at each miss, and the presenter's VRAM snapshot) is 4.6-7.6% of the samples.

### 25.2 The ideas, each measured on its own

Medians of draw ms per capture (replay ms minus the presenter latches, `PS2X_GS_THREAD=0`, so it is frontend + backend
work on one thread), builds alternated in one session (`work_er143\scripts\ab.sh`; without alternation the
run-to-run spread is about 10%). Every build replayed all 10 captures to the reference hashes. Speed-ups against the
original build of the same session (ranges where several sessions measured it):

| Build | What it adds | Gameplay (cap. 4) | Menu (cap. 1) | Beach (ER-141 cap. 1) | FMV | Logo |
|---|---|---|---|---|---|---|
| before, ms | | 26.3-28.6 | 28.6-31.0 | 33.3-36.0 | 299-318 | 351-374 |
| 1 | per-primitive setup, inlined swizzled access, decoded CLUT, SSE bilinear | 1.41-1.43x | 1.44-1.46x | 1.29-1.31x | 1.37-1.38x | 1.21-1.22x |
| 2 | + deferred page copy (address computed twice per write) | 1.33-1.34x | 1.34-1.39x | 1.29-1.31x | 1.52-1.53x | 0.99-1.00x |
| 3 | deferred copy with one address computation per write (`er143WritePixel`) | 1.46-1.53x | 1.54-1.57x | 1.42-1.46x | 1.67-1.68x | 1.18-1.21x |
| 4 | + exact span bounds for triangles (bisection on the monotone edge functions) | 1.44x | 1.46x | 1.41x | 1.68x | 1.21x |
| 5 = final | build 3 + sprite texture coordinates once per column / row (span bounds removed again: no gain, the gameplay triangles are small) | 1.50x | 1.53x | 1.45x | 1.71x | 1.30x |

Final build against the original, all captures (3 rounds x 5 replays each, alternated):

| Capture | Before, ms | After, ms | Speed-up |
|---|---|---|---|
| ER-142 0 (in-game menu) | 21.2 | 14.3 | 1.48x |
| ER-142 1 (in-game menu) | 29.7 | 19.1 | 1.56x |
| ER-142 2 (menu) | 17.4 | 12.8 | 1.36x |
| ER-142 3 (in-game menu) | 26.7 | 17.2 | 1.56x |
| ER-142 4 (gameplay, Waterfall Cavern corridor) | 27.4 | 18.2 | 1.51x |
| ER-141 0 (gameplay, corridor, thread on) | 26.0 | 17.2 | 1.51x |
| ER-141 1 (gameplay, beach, thread on) | 34.5 | 24.5 | 1.41x |
| ER-200 Agetec logo (movie) | 300.1 | 176.7 | 1.70x |
| ER-200 opening FMV | 311.9 | 181.3 | 1.72x |
| ER-200 FromSoftware logo | 371.1 | 280.5 | 1.32x |

**Band-parallel workers: not built (they do not pay now).** A temporary diagnostic (removed) timed every primitive by
its bounding box: in gameplay 60-75% of draw time is in primitives of 64-4,096 pixels and only 13-37% in primitives
over 16,384 pixels (the movie and logo frames are all large sprites). Splitting single primitives across 4 workers
would gain at most 1.1-1.4x in gameplay (Amdahl). Splitting the screen into bands across primitives would cover the
small ones too, but every band worker would need (a) a page-dependency tracker for render-to-texture (a primitive
sampling pages that another band's earlier primitive wrote), and (b) the texture page cache's single sequential
state (which page is cached, whether it is stale) rebuilt exactly after each batch: that cache is part of the output
(ER-142), and its stale reads depend on the global order of texel reads. Both are exact in principle, but they are a
new subsystem with its own proof burden, and today the GS thread is not the bound (the game thread is, 25.4). A
follow-up for after ER-139.

### 25.3 Proofs

| Proof | Result |
|---|---|
| `er142_gs_replay` (final build), the 10 format-1 captures, 3 replays each: `PS2X_GS_RASTER` = 0 / 1 x `PS2X_GS_THREAD` = 0 / 1 / check, plus `PS2X_GS_RASTER=check`, each with `PS2X_SPRITE_FLIP` = 1 and 0 (14 settings) | per capture one end-VRAM SHA-256 and one presented-frames digest, equal to ER-231's final references for the same thread / sprite setting in all 140 cases (capture 2 with the sprite fix differs from its live hash as before, ER-200); latch, result and local-to-host mismatches 0 |
| Check mode in those replays (rasteriser check, and thread check with each rasteriser) | per setting 675 presented frames, 703 local-memory + backend-state compares (the texture page included), 18 returned values: 0 mismatches, 0 padding-only |
| `er177_gs_diff.py` | not needed: the rasteriser changes no GS input (a capture records the frontend's op stream, upstream of the rasteriser), and the replays compare the end local memory and every presented frame directly; the capture format and layout fingerprint are unchanged |
| Live check mode, final build (run 3: boot, logos, FMV, title, CONTINUE, save room, corridor with camera turns, pause menu and its Options screen) | 4,807 presented frames, 5,400 compares of local memory and backend state, 593 returned values (StoreImage reads, clears): **0 mismatches**; 2 padding-only state differences (bytes 6, 7, 25 of `GSTransferCommand`, the known ER-141 kind, not counted) |
| `PS2X_GS_RASTER=0` | runs the original code (the `[er143] rasteriser: off` line; the replays above) |

Why the result cannot change (beyond the tests): every per-pixel value comes from the same expressions on the same
operands in the same order (taking a sub-expression out of a loop does not change its float value under
`/fp:precise`); local memory is addressed by the same templates and tables; the decoded CLUT holds `LookupCLUT`'s own
results and is rebuilt whenever its inputs may change; the SSE filter is lane-wise the same IEEE operations; the
deferred page copy is taken before any byte of its page can change, so it equals the eager copy, and the texel reads
keep their order. The capture state (and so ER-141's state compare) includes the cached page's bytes, which matched
in every compare.

### 25.4 Live speed (runs 1 and 2; temporary counters, removed before the final build)

ER-231's counters, re-made for this card (`work_er143\scripts\er143_stats.h`, `er143_diag.py`, `er143_fps.py`):
once a second the frames (DISPFB1 changes at VBlanks), game-thread busy ms per frame, CPU per thread, the StoreImage
wait, and the GS thread's own busy ms (ER-141's worker counter; it includes its short spin before each sleep). The
rasteriser was switched every 10 s in-run (`PS2X_ER143_ALT=1`; the switch flips the backend between primitives on the
GS thread), so both see the same scene; the first second after a switch is dropped. GS thread on (the default) in
both runs. Medians:

| Scene (run) | Samples old / new | FPS old / new | Game-thread busy ms per frame | **GS-thread ms per frame** | StoreImage wait ms per frame | Process CPU ms/s |
|---|---|---|---|---|---|---|
| Boot, logos, title (1) | 18 / 23 | 59.9 / 59.9 | 16.7 / 16.7 | 8.6 / 4.7 | 0 / 0 | 1,608 / 1,327 |
| Save room, standing (1) | 9 / 4 | 20.0 / 20.0 | 39.2 / 38.2 | **20.0 / 15.7** | 1.72 / 1.72 | 1,219 / 1,109 |
| Cave corridor, standing (1) | 26 / 22 | 10.0 / 10.0 | 88.2 / 86.9 | **28.7 / 18.9** | 3.17 / 1.81 | 1,230 / 1,112 |
| Walking back (1) | 9 / 17 | 10.0 / 10.0 | 93.7 / 91.8 | 18.3 / 11.2 | 3.31 / 1.82 | 1,141 / 1,107 |
| Beach (1) | 44 / 43 | 7.1 / 7.2 | 132.8 / 132.6 | **38.6 / 27.1** | 3.05 / 1.87 | 1,328 / 1,243 |
| NEWGAME in-game cutscene, first part (2) | 40 / 41 | 6.5 / 6.7 | 148.2 / 144.2 | **54.4 / 37.8** | 2.99 / 1.78 | 1,378 / 1,318 |
| NEWGAME in-game cutscene, heavier part (2) | 75 / 73 | 7.0 / 7.2 | 133.0 / 126.1 | **85.5 / 56.9** | 10.96 / 1.94 | 1,547 / 1,407 |

The frame rate stays where the game thread puts it (VU1, sections 23-24); the rasteriser frees the GS thread
(1.4-1.5x less work), so the game thread waits less at the once-per-frame StoreImage readback (1.8-1.9 ms instead of
3.0-3.3 ms in gameplay). In the cutscene's heavier part the old GS thread was close to the frame time (85 of 140 ms)
and the wait was 11 ms; there the new one gives 7.0 -> 7.2 FPS. Once ER-139 makes VU1 fast, the GS thread becomes the
bound: about 19 ms per corridor frame now, against the 16.7 ms budget.

### 25.5 Runs (Wed 25 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes; LuciDin drove; run tables per handoff item 7)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1 | 14:34:49 | counters, rasteriser alternating every 10 s | boot, FMV skipped, CONTINUE, save room, cave corridor, beach | 25.4; closed by LuciDin at 248 s; no fault in the log |
| 2 | 21:50:50 | the same | NEW GAME, opening story, in-game cutscene | 25.4; ended by the script at 300 s; no fault |
| 3 | 21:57:04 | final, `PS2X_GS_RASTER=check` | boot, logos, FMV, CONTINUE, save room, corridor, camera, pause menu (Options) | 0 mismatches (25.3); closed by LuciDin at 114 s |

Logs `C:\rs\recomp\er143_r*_stdout.txt` / `_stderr.txt`, shots `C:\rs\recomp\shots\er143_r*`, replay and A/B logs
`C:\rs\recomp\work_er143\logs\`, builds `work_er143\logs\build*`.

### 25.6 Files

| File | What |
|---|---|
| `patches/er143_gs_raster.patch` | the change (SHA-1 in `patches/README.md`); working copy `C:\rs\recomp\patches\`; forward-applies to the post-patch-17 files giving `game_build`'s, reverse-applies on `game_build` |
| `tools/recomp/ER-143_gs_raster.md` | the change, the switches, the files |
| `C:\rs\recomp\work_er143\` | `pre\` (files before ER-143), `pre_bin\` (the exes before), `b1_bin\` to `b5_bin\` (the measured builds), `final_bin\`, `final_game\`, `final_src\`, `a\` / `b\` (patch base and result), `applytest\`, `revtest\`, `scripts\` (`replay_all.sh`, `matrix.sh`, `ab.sh`, `ab_all.sh`, `abms.py`, `drawms.py`, `cmpsum.py`, `profile.sh`, `prof_report.py`, `make_patch.sh`, `eol.py`; temporary counters `er143_stats.h`, `er143_diag.py`, `er143_fps.py`), `logs\` |
| `C:\rs\recomp\scripts\er143_run.ps1` | run script (`er231_run.ps1` with `-Raster`, `-Alt`, `-Stats`) |

### 25.7 Not verified / Unconfirmed / left open

- Paths the game never used in the replays or the live check run are covered by reading only: CT16 / CT16S / CT24
  frames, Z16 / Z16S, T4 / T4HL / T4HH / T8H textures, fog, DATE, FBMSK, PABE, REGION_REPEAT. They are the original
  expressions on the decoded state (25.3), and check mode would catch any difference wherever the game uses them
  (which formats this game uses was not counted).
- One live run per comparison, one save, one machine; the save room had only 4 samples with the new rasteriser
  (LuciDin moved on after about 15 s). The GS-thread figure includes its spin before sleeping (about 4 us per sleep,
  ER-231).
- The movies were not timed live (they already hold 30 pictures a second; the replays show 1.7x less drawing).
- Band-parallel workers: not built (25.2; follow-up after ER-139).
- The upload path (`UploadImage`, one function-table write per pixel) is unchanged; it is about 14% of the GS
  thread's samples on the FromSoftware logo capture.
- `ps2x_tests` not run.

## 26. ER-253: faster host-to-local uploads, the same writes (Thu 26 Nov 2026)

Written by ER-253 (Opus 5.5, medium), work Thu 26 Nov 2026 from 03:25 Eastern. Question: take the per-pixel cost out
of `GSCpuBackend::UploadImage` (one switch, one `Settle`, one call through the psm function table, one division and
remainder per pixel; about 14% of the GS thread's samples on the FromSoftware logo capture, 25.7) with the same writes
in the same order, the original path kept selectable. **Short answer: done and proven As-Shipped. A nineteenth local
patch, `patches/er253_gs_upload.patch` (one file, `gs_cpu_backend.cpp`), writes uploads with loops specialised per
destination psm; it rides on ER-143's switch (`PS2X_GS_RASTER=0` = the original loop, `check` = compared live with it
in ER-141's shadow backend). Drawing the FromSoftware logo capture takes 1.29x less time, the Agetec logo and the
opening FMV 1.13x less, one menu capture 1.23x less; gameplay captures are unchanged (their uploads are small). The
upload's share of the logo replay's GS-thread samples falls from 13.7% to 2.3%. Every capture replays to ER-143's end
VRAM and presented frames in all 14 settings, replay check mode 0 mismatches, and a randomized test of both loops over
all 13 upload formats gives 0 differences in 209 million pixels.** The change: `tools/recomp/ER-253_gs_upload.md`.

### 26.1 The change, in two steps

| Build | What | Logo | Agetec | FMV | Menu (ER-142 cap. 2) | Gameplay / other menus |
|---|---|---|---|---|---|---|
| before (ER-143 final), draw ms | | 271.8 | 176.5 | 182.0 | 12.9 | 13.9-23.3 |
| 1 | one loop per psm, `PixelStorageTraits<psm>::Write` per pixel with the psm's table, column / row stepped instead of divided, one `Settle` per upload | 1.20x | 1.08x | 1.10x | 1.18x | 1.00-1.03x |
| 2 = final | + page number and table row once per run of pixels within one transfer row and one page column (`Address`'s own expression per pixel, `Write`'s store body) | 1.26x | 1.12x | 1.15x | 1.24x | 0.99-1.02x |

Medians of draw ms (replay ms minus the presenter latches; `PS2X_GS_THREAD=0`, `PS2X_GS_RASTER=1`, sprite fix on), the
three builds alternated in one session, 3 rounds x 5 replays per capture (`work_er253\scripts\ab.sh`, `abms.py`).

Final build against the original (a second alternated session, same method):

| Capture | Before, ms | After, ms | Speed-up |
|---|---|---|---|
| ER-142 0 (in-game menu) | 13.6 | 13.6 | 1.00x |
| ER-142 1 (in-game menu) | 18.2 | 18.2 | 1.00x |
| ER-142 2 (menu) | 12.5 | 10.2 | 1.23x |
| ER-142 3 (in-game menu) | 17.3 | 16.8 | 1.03x |
| ER-142 4 (gameplay, Waterfall Cavern corridor) | 17.5 | 17.6 | 0.99x |
| ER-141 0 (gameplay, corridor, thread on) | 17.3 | 16.9 | 1.02x |
| ER-141 1 (gameplay, beach, thread on) | 23.9 | 22.7 | 1.05x |
| ER-200 Agetec logo (movie) | 178.3 | 158.5 | 1.13x |
| ER-200 opening FMV | 176.8 | 156.9 | 1.13x |
| ER-200 FromSoftware logo | 272.6 | 210.9 | **1.29x** |

The gameplay differences are within the run-to-run spread (about 2-5% between sessions here). GS-thread profile
(ER-104's sampler, `PS2X_GS_THREAD=1`, 6 s of repeated replays): `UploadImage` inclusive is 2.3% of the logo replay's
samples (about 4.4% of the GS thread's busy samples; ER-143's profile of the same capture had 13.7% of samples) and 0.3%
of the FMV replay's. This session's before profile has no symbols (the copied exe's PDB path points at the rebuilt
tree), so the before share is ER-143's profile (25.7); the timings above are this session's.

Why the result cannot change (beyond the tests): each pixel is written at the coordinates `advancePixel` computes
(DSAX + copiedPixels mod width, DSAY + copiedPixels / width, stepped instead of divided), at `Address`'s pixel address
with the same table (`PageId` depends on x only through x / page width, which a run keeps constant; the table row is
`[DBP mod 32][y mod page height]`), with `Write`'s byte address, shift and store, in pixel order; the values are taken
from the same bytes the same way. The transfer state ends as the per-pixel loop leaves it (x / y stay on the last pixel
when the transfer completes; a tail shorter than one pixel is dropped). ER-143's deferred page copy is settled before
the first write and not again: nothing in an upload defers a new copy, so the original's later `Settle` calls do
nothing. A transfer state whose x / y are not at copiedPixels' position takes the original loop.

### 26.2 Proofs

| Proof | Result |
|---|---|
| `er142_gs_replay` (final build), the 10 format-1 captures, 3 replays each, ER-143's 14 settings (`PS2X_GS_RASTER` = 0 / 1 x `PS2X_GS_THREAD` = 0 / 1 / check, plus `PS2X_GS_RASTER=check`, each with `PS2X_SPRITE_FLIP` = 1 and 0; `work_er253\scripts\matrix.sh`) | per capture one end-VRAM SHA-256 and one presented-frames digest, equal to ER-143's final results for the same setting in all 140 cases (`cmpsum.py`: 0 differences in each of the 14 settings); latch, result and local-to-host mismatches 0 |
| Check mode in those replays (rasteriser check: the new loops against the original in the shadow; thread check with each setting) | per setting 675 presented frames, 703 local-memory + backend-state compares (the transfer state included), 18 returned values: 0 mismatches, 0 padding-only (the same counts as ER-143) |
| The A/B replays (all builds, every capture, 15 replays each) | every replay's end VRAM equal to the live hash (capture 2 with the sprite fix differs from its live hash as before, ER-200) |
| Randomized test of both loops (`work_er253\er253_upload_test.cpp`, built through a temporary CMake target, removed): two CPU backends with the same random 4 MiB local memory, one on the original loop, one on ER-253's; for each of the 13 upload formats (plus psm 0x3F) 3,000 transfers with random DBP / DBW (0 included) / DSAX / DSAY (up to 2047) / width (1-700) / height (1-70), fed in random chunks of 1-3,000 bytes (many not a multiple of the pixel size, so tails are dropped mid-transfer) | the transfer state equal after every one of 404,339 uploads, local memory equal after each transfer: 209 million pixels, **0 differences**. A planted bug (x one off on completion, one table index swapped) gave mismatches in every format it touched (state and memory both caught) |
| `PS2X_GS_RASTER=0` | runs the original upload loop (the replays above with rasteriser 0, and check mode's shadow) |

The captures exercise T8 uploads (the FromSoftware logo profile shows `er253UploadWide<T8, 1>`) and CT32 uploads (the
FMV profile shows `er253UploadWide<CT32, 4>`); which formats the other captures upload was not counted. The randomized test covers the rest, including
CT24, CT16 / CT16S, Z32 / Z24 / Z16 / Z16S, T8H and the three T4 formats, which the game may never upload.

### 26.3 Files

| File | What |
|---|---|
| `patches/er253_gs_upload.patch` | the change (SHA-1 in `patches/README.md`); working copy `C:\rs\recomp\patches\`; forward-applies to the post-patch-18 file giving `game_build`'s, reverse-applies on `game_build` |
| `tools/recomp/ER-253_gs_upload.md` | the change, the switch, the file |
| `C:\rs\recomp\work_er253\` | `pre\` (the file before ER-253, and the CMake file kept while the test target was in), `pre_bin\` (the replay exe before = ER-143's final), `b1_bin\`, `b2_bin\`, `final_bin\`, `b2_src_gs_cpu_backend.cpp`, `a\` / `b\` (patch base and result), `applytest\`, `revtest\`, `er253_upload_test.cpp` / `.exe`, `scripts\` (`replay_all.sh`, `matrix.sh`, `cmpsum.py`, `ab.sh`, `abms.py`, `drawms.py`, `make_patch.sh`, `build_test.bat`), `logs\` |

The game exe (`game_build\out\game\ps2xRuntime\ps2EntryRunner.exe`) was rebuilt with the change (it links; not run).

### 26.4 Not verified / left open

- No live run (the game exe was built, not started; the card made a live check run optional, and the replay proof
  covers the upload path). A live `PS2X_GS_RASTER=check` run would compare the loops on every upload of a session.
- Live speed not measured: the movies and logos already run at their own picture rate and gameplay uploads are small,
  so no FPS change is expected (the GS thread is not the bound before ER-139, sections 23-25).
- Which upload formats the game uses beyond T8 and CT32 was not counted; the others are covered by the randomized test
  and by reading.
- `PerformLocalToLocalTransfer` (local-to-local copies, one read and one write through the function tables per pixel)
  is unchanged; it did not show in the profiles.
- `ps2x_tests` not run.

## 27. ER-145: small port speed batch: the presenter latch, the page cache, LTCG and AVX2 (Thu 26 Nov 2026)

Written by ER-145 (Opus 5.5, medium). Work ran Thu 26 Nov 2026 from 03:46 Eastern; the live runs ran 13:13-13:22
(LuciDin drove them). Question: five small speed items left after ER-141 / ER-143 / ER-253, each measured on its own,
each behind a switch with the original path still selectable: (1) the presenter latch (ER-142: about 4.9 ms per
latch), (2) the presenter lock in `UploadFrame` (ER-104: about 1.5 ms), (3) the texture page cache (8 KiB recopy per
miss), (4) an LTCG study, (5) an `/arch:AVX2` study as an EX option. **Short answer: (1) done. Most of ER-142's
4.9 ms was the replay tool's own SHA-256 of each presented frame; the real latch took 0.8-1.1 ms and now takes
0.27-0.47 ms (2.1-3.1x less), with the same frames. It is shipped as a twentieth local patch,
`patches/er145_gs_present.patch` (default on, `PS2X_GS_PRESENT=0` = the original latch, `check` = proof mode).
(2) Dropped: ER-141 already covers it, so the game thread no longer waits on the presenter. (3) Dropped: ER-143's
deferred copy already covers it, leaving about 0.1 ms per gameplay frame. (4) LTCG gives the same results on every
capture, no gain on the GS side, and 6-7% less game-thread (VU1) work live (cave corridor 10 -> 12 FPS). It is a
build option, OFF by default, opt-in until ER-139's compare mode can check VU1 under it (LuciDin). (5) AVX2 gives the
same results, no FMA in the exe, and no clear gain (save room 4% less, corridor none). It is a build option, OFF
(EX).** The change: `tools/recomp/ER-145_gs_present.md`.

### 27.1 What the latch really costs

ER-142's replay tool times each latch together with `er142PresentationDigest`, a SHA-256 of the 1.25 MiB presented
frame. That hash is the tool's own check, and the live game does not compute it. A digest timer, now in the tool
(each replay line prints `digest <ms>`), separates the two. With the thread off (`PS2X_GS_THREAD=0`, ER-253's
build), 5 replays:

| Capture | Latches | Latch time, ms per replay | of which digest | Presenter per latch |
|---|---|---|---|---|
| ER-142 4 (gameplay) | 9 | 36.9 | 28.5 | 0.93 ms |
| ER-142 1 (menu) | 5 | 20.2 | 15.4 | 0.96 ms |

So about 3.2 ms of each 4.1 ms "latch" in the replay is hashing. A sampler profile of the same replay
(ER-104's `er104_sampler`) splits the remaining ~1 ms: the 4 MiB snapshot `memcpy` plus a fresh buffer is about a
fifth. The conversion is the rest: `CopyFrameToHostRgba` with one call through `m_readVramFuncs` per pixel, after a
`vector::assign` that zeroed the whole 640 x 512 buffer (half of the conversion's samples).

### 27.2 The change, part by part

Medians of presenter ms per latch ((latch ms - digest ms) / latches), all 10 format-1 captures, 3 rounds x 5 replays,
settings alternated per round, thread off:

| Build / setting | Per latch (range over the 10 captures) |
|---|---|
| original (`PS2X_GS_PRESENT=0`) | 1.01-1.14 ms (session A) / 0.81-0.99 ms (session B) |
| faster conversion, full snapshot | 0.57-0.77 ms (A) |
| page snapshot, original conversion | 0.55-0.71 ms (A) |
| both, buffer reused | 0.35-0.51 ms (A) |
| both, buffer not reused | 0.48-0.68 ms (B) |
| **final** (both, buffer reused) | **0.27-0.47 ms (B): 2.1-3.1x less than the original** |

Session A's three middle rows all reused the frame buffer as well. A temporary knob meant to turn the reuse off did
not (`clear()` keeps the capacity), which was found later. Session B measured the reuse alone: about 0.2 ms per latch
(the page faults of a fresh 1.25 MiB buffer each latch). Each of the three parts is worth about 0.2 ms. Tried and
dropped: taking the page number and the swizzle-table row once per run of pixels (as ER-253's upload loops do) gave
no gain over `Read` inlined (0.37-0.53 vs 0.38-0.52 ms). The drawing time (replay minus latches) is unchanged in
every row.

What the page set is: for each frame the conversion may read (each enabled display circuit's frame with its read
origin, the preferred source, and the context frames it falls back to when a display base is 0), every page under the
pixel rectangle and the page after it, wrapped at 4 MiB. For a 640 x 448 CT32 frame 640 pixels wide in memory, that
is 14 page rows of 10 pages plus one, about 1.1 MiB instead of 4 MiB (computed from the formula, not counted in the
runs). Details: `tools/recomp/ER-145_gs_present.md`.

Live meaning (an estimate, not measured live): the presenter latches once per guest VBlank tick, up to 60 times a
second. That is roughly 50-60 ms of presenter-thread work a second before and 20-30 ms after. With the GS thread on,
the snapshot copy runs on the GS thread, which then copies about a quarter of the bytes it did. Neither thread is the
bound before ER-139 (sections 23-25), so no FPS change is expected now.

### 27.3 Items dropped, and why

**(2) Presenter lock in `UploadFrame`.** ER-104's 1.5 ms was measured before ER-141, when the snapshot was taken
under the backend mutex on the game's GS path. Since ER-141 (default on), the snapshot is a ring command executed by
the GS thread at the latch's point of the stream. The conversion holds no lock the game thread takes. `UploadFrame`'s
copy of the latched frame holds only `m_presentationMutex`, which only the presenter and the ER-142 hook take. With the
thread off, the backend mutex is held for the snapshot `memcpy` only, which ER-145 shrinks from 4 MiB to the page
set. Nothing is left to do.

**(3) Texture page cache.** A temporary counter (removed) on the 10 captures, one replay each, thread off:

| Capture | Lazy misses (no copy) | Deferred copies made (`Settle`) | Eager misses (copy; CLUT loads) |
|---|---|---|---|
| ER-142 4 (gameplay) | 19,653 | 47 | 131 |
| ER-141 0 / 1 (corridor / beach) | 19,040 / 39,723 | 29 / 34 | 121 / 33 |
| ER-142 0-3 (menus) | 7,876-23,437 | 22-232 | 24-232 |
| ER-200 Agetec / FMV | 632,820 | 39 | 0 |
| ER-200 FromSoftware logo | 44,800 | 280 | 0 |

Since ER-143, a miss copies nothing until its page is written. What is left is 46-464 copies of 8 KiB per
frame in these captures (178 in gameplay, about 0.1 ms; ER-104 measured 2.7 ms before ER-143). A multi-page cache would also have to keep
the single page's stale-read behaviour exactly (part of the output, ER-142) for no measurable gain. **Not changed.**

### 27.4 Proofs (As-Shipped)

| Proof | Result |
|---|---|
| `er142_gs_replay` (final build), the 10 format-1 captures, 3 replays each, 26 settings: ER-253's 14 (`PS2X_GS_RASTER` = 0 / 1 x `PS2X_GS_THREAD` = 0 / 1 / check, plus `PS2X_GS_RASTER=check`, each with `PS2X_SPRITE_FLIP` = 1 and 0) with the presenter on, plus `PS2X_GS_PRESENT` = 0 / check x thread 0 / 1 / check x sprite fix 1 / 0 | per capture one end-VRAM SHA-256 and one presented-frames digest, equal to ER-253's final results for the same setting in all 260 cases (ER-253's `cmpsum.py`: 0 differences in each setting); latch, result and local-to-host mismatches 0 |
| Presenter check in those replays (page snapshot poisoned with 0xA5 outside the page set) | 4,050 latches, 0 mismatches |
| LTCG, AVX2 and LTCG + AVX2 replay builds, thread 0 / 1 / check | the same end VRAM and presented frames as ER-253's (0 differences in all 9) |
| Live check mode, final build (run 4: boot, logos, opening FMV about 20 s, title, CONTINUE, save room, cave corridor with camera turns; `PS2X_GS_PRESENT=check`, `PS2X_GS_RASTER=check`) | presenter: 3,600 latches reported, **0 mismatches** (no `CHECK MISMATCH` line in the whole run); ER-141 / ER-143 / ER-253 check: 4,027 presented frames, 4,800 local-memory + state compares, 773 returned values, **0 mismatches** (2 padding-only state differences, the known ER-141 kind). This is also the live check of ER-253's upload loops that spike 26.4 left open |
| `PS2X_GS_PRESENT=0` | runs the original latch (the `[er145] presenter: off` line; the replays above) |
| Patch | forward-applies to the post-patch-19 files giving `game_build`'s, reverse-applies on `game_build` |

Why the frames cannot change, beyond the tests: the conversion reads the same pixels with the same `Read` template and
table, and stores the same bytes. Every byte the original zeroed is zeroed, and every byte it wrote is written. Every
page any of those reads can touch is in the page set (the address formula above). A reused buffer is rewritten
completely.

### 27.5 LTCG and AVX2 (items 4 and 5)

Two CMake options for the runtime library, both OFF by default and unchanged in `tools/recomp/build_game.bat`:
`PS2X_RUNTIME_LTCG` (`/GL` for ps2_runtime, `/LTCG` for the game and replay links) and `PS2X_RUNTIME_AVX2`
(`/arch:AVX2` for ps2_runtime). `/fp:precise` and every other flag stay as they are. Under `/arch:AVX2` the game exe
holds **no FMA instruction** (`dumpbin /disasm`: 0 `vfmadd` / `vfmsub` / `vfnmadd` / `vfnmsub`; 3,756 lines use ymm
registers), so the compiler did not contract any multiply-add.

Replay (GS only), draw ms and presenter ms per latch, the four builds alternated, 3 rounds x 5 replays:

| | final | LTCG | AVX2 | LTCG + AVX2 |
|---|---|---|---|---|
| Draw, gameplay captures (ER-142 4, ER-141 0 / 1) | 16.35 / 15.90 / 21.59 | 16.86 / 16.32 / 21.97 | 16.68 / 16.23 / 22.12 | 17.23 / 16.67 / 22.58 |
| Draw, FromSoftware logo | 193.8 | 216.9 | 193.1 | 210.8 |
| Draw, Agetec / FMV | 149.6 / 149.1 | 151.5 / 150.8 | 149.7 / 149.6 | 150.5 / 149.8 |
| Presenter per latch | 0.26-0.41 | 0.26-0.40 | 0.26-0.40 | 0.26-0.45 |

On the GS side LTCG is 1-3% slower in gameplay and 12% slower on the FromSoftware logo (seen in two sessions). AVX2 is
within 2%.

Live (the game thread, which is VU1-bound), one run per build, LuciDin drove the same route (`p.ps2`, save room
standing about 30 s, cave corridor standing about 30 s). Game-thread busy ms per frame = (wall - guest idle) / frames,
ER-143's temporary counters (inserted for these builds only, removed after; medians of 1 s samples):

| Scene | As-Shipped (run 1) | LTCG (run 2) | AVX2 (run 3) |
|---|---|---|---|
| Save room | 20 FPS, 38.5 ms (42 samples) | 20 FPS, **36.2 ms** (47) | 20 FPS, 36.8 ms (40) |
| Cave corridor | 10 FPS, 86.9 ms (27) | **12 FPS, 81.0 ms** (66) | 10 FPS, 87.6 ms (62) |

LTCG cuts the VU1-bound game thread's work by 6-7% (ER-104's estimate was 5-10%). Cross-file inlining is the likely
reason (ER-104 named `normalizeOperand`, called from the VU1 upper / lower files: Unconfirmed, not profiled). AVX2
shows no clear gain. **LTCG stays opt-in** (LuciDin, Thu 26 Nov 2026, about 13:22 Eastern): the GS results are proven
identical, but VU1's results under LTCG are not compared bit for bit. That needs ER-139's interpreter compare mode
(follow-up). That they are identical rests on `/fp:precise` being unchanged (MSVC does not reassociate or contract
under it); **Unconfirmed** until compared. **AVX2 stays an EX option, OFF** (no gain; the exe would need an AVX2 CPU).

### 27.6 Runs (Thu 26 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes; LuciDin drove; run tables per handoff item 7)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1 | 13:13:24 | As-Shipped + counters | boot, FMV skipped, CONTINUE, save room, cave corridor | 27.5; closed by LuciDin at about 110 s (the run script's own output was cut short by a pipe, so it did not close the window itself); no fault in the log |
| 2 | 13:15:32 | LTCG + counters | the same | 27.5; closed by the script at 150 s; no fault |
| 3 | 13:18:27 | AVX2 + counters | the same | 27.5; closed by LuciDin at 120 s; no fault |
| 4 | 13:20:43 | final, `PS2X_GS_PRESENT=check`, `PS2X_GS_RASTER=check` | boot, logos, FMV, CONTINUE, save room, corridor, camera | 0 mismatches (27.4); closed by LuciDin at 100 s in the corridor |

Logs `C:\rs\recomp\er145_r*_stdout.txt` / `_stderr.txt` / `_script.txt`, shots `C:\rs\recomp\shots\er145_r*`, run
script `C:\rs\recomp\scripts\er145_run.ps1` (`er143_run.ps1` plus `-Exe` and `-Present`).

### 27.7 Files

| File | What |
|---|---|
| `patches/er145_gs_present.patch` | the change (SHA-1 in `patches/README.md`); working copy `C:\rs\recomp\patches\` |
| `tools/recomp/ER-145_gs_present.md` | the change, the switch, the build options |
| `C:\rs\recomp\work_er145\` | `pre\` (files before ER-145), `pre_bin\` (ER-253's replay exe), `b0_bin\` (digest timer only), `b1_bin\`, `b2_bin\`, `final_bin_v1\` (no buffer reuse), `final_bin\`, `final3_bin\`, `final_game\`, `ltcg_bin\`, `avx2_bin\`, `ltcg_avx2_bin\`, `diag_as\` / `diag_ltcg\` / `diag_avx2\` (the live timing builds), `b2_src_er145_gs_present.inl`, `a\` / `b\` (patch base and result), `applytest\`, `revtest\`, `prof\`, `scripts\` (`replay_all.sh`, `matrix.sh`, `abparts.sh`, `abbuilds.sh`, `latchms.py`, `profile.sh`, `prof_report.py`, `make_patch.sh`, `build_er145.bat`, `er145_diag.py`, `edit_*.py`), `logs\` |

### 27.8 Not verified / Unconfirmed / left open

- VU1's results under LTCG or AVX2 are not compared bit for bit (needs ER-139's compare mode). The GS replays are
  identical with both.
- One live run per build and one save. The save room and corridor numbers are medians of 27-66 samples, but there is no
  in-run A/B (build flags cannot switch in-run), so run-to-run drift is not separated out. FPS steps by 60/n.
- The presenter's live time was not measured (no counter on the presenter thread); 27.2's live figures are estimates
  from the replay times and the latch rate.
- The page set's size in the captures was not counted; 1.1 MiB is computed from the formula.
- Two-circuit output (both CRTs merged), field-mode presentation and the black-frame fallback are covered by reading
  and check mode only; which of them the game uses was not counted (the page set covers them all).
- Why LTCG makes the FromSoftware logo's drawing 12% slower was not traced.
- The run-4 route did not reach the pause menu (LuciDin closed it in the corridor), so the menus' latches were checked
  in the replays only (four menu captures).
- `ps2x_tests` not run.

## 28. ER-139: VU1 static recompilation, the design (Thu 26 Nov 2026)

Written by ER-139 (Opus 5.5, xhigh), from 13:30 Eastern. Design only: nothing built, no run. The full design is
`docs/vu1_recomp_design.md`; this section is its summary. **Short answer: the four VU1 microprograms (146-220
instruction pairs, one vertex loop and two XGKICKs each, no indirect jumps, no D / T bits) have exactly one
pipeline state at every block start, so every stall, latency and flag / Q / P visibility is known at translation
time; only the XGKICK packet lengths and the loop counts are data. A Python generator (`tools/recomp/vu1recomp/`,
to be written) emits one C++ function per program whose state equals the interpreter's at every pair boundary,
calling exact helpers transcribed from the interpreter, with the XGKICK copy done lazily but at the interpreter's
exact cycles, and a bail-out into the interpreter for anything unusual (unknown program or entry, budget,
malformed packet). `PS2X_VU1_RECOMP` = 1 / 0 / check. Proof: a VU1 run capture with an offline replay (which also
answers ER-145's LTCG question for VU1), a differential test of the helpers, live check mode, byte-identical
PATH1 packets. Expected (Unconfirmed): VU1 4-6x faster with the helpers as transcribed, 8-10x with proven faster
flag paths; the corridor game thread from about 87 ms to about 16-26 ms, then the GS thread (18.9 ms) bounds the
frame.** The generated C++ stays outside git (LuciDin, Thu 26 Nov 2026).

Findings on the way: the `.DVP.overlay..*` sections of the ELF hold filler bytes, not code (the code is the
`.vudata` load copies named by `.DVP.ovlytab`; Decomp `docs/toolchain.md` 2.3 reads them as debugger copies);
ER-141's corridor profile re-read by function shows the interpreter's time as about 52% cycle model and about 42%
exact arithmetic (design section 7). Build cards ER-139a (capture and replay), ER-139b (runtime side and helpers),
ER-139c (generator), optional ER-139d (fast flag paths): design section 8. Evidence scripts
`tools/recomp/er139_vu_dump.py` and `tools/recomp/er139_vu_sched.py` (their outputs are game data, in
`C:\rs\recomp\work_er139\out\`).

## 29. ER-257: VU1 run capture and offline replay (ER-139's build card 1) (Thu 26 Nov 2026)

Written by ER-257 (Opus 5.5, medium), Thu 26 Nov 2026, 15:00-20:10 Eastern. ER-139's design (section 28,
`docs/vu1_recomp_design.md`) asked for a VU1 run capture with an offline replay first (its card "ER-139a"): the proof
harness for the recompiler cards ER-258 / ER-259, the interpreter half of ER-145's LTCG question, and answers to the
design's open questions Q1-Q3. Change: the twenty-first local patch `er139_vu1_capture.patch` (diagnostic, off by
default); how it works and the file format: `tools/recomp/ER-139_vu1_capture.md`.

### 29.1 What was built

- `PS2X_VU1_CAPTURE=<folder>` turns on statistics (every 600 VBlank ticks: runs, VU cycles and host ms per program
  window and entry kind, game frames counted as DISPFB1 changes), a log line per VIF1 `MPG` upload and per change of
  micro memory, and F9 / `PS2X_VU1_CAPTURE_AT` capture arming (`PS2X_VU1_CAPTURE_FRAMES` game frames per capture).
- A capture holds, per VU1 run, the interpreter's whole state at `VU1Interpreter::run`'s entry and exit (366 fields,
  4,697 bytes plus the XGKICK bytes copied so far; never padding), the VU1 data memory as deltas, every PATH1 packet,
  and micro memory images.
- `er139_vu1_replay` (CMake target, `tools/recomp/build_vu1_replay.bat`) replays every run through the same
  `VU1Interpreter::run` the game links and compares exit state, data memory and packets. `build_vu1_replay.bat ON
  OFF` / `OFF ON` / `ON ON` builds it with ER-145's LTCG / AVX2 options in separate trees.
- Run script `C:\rs\recomp\scripts\er257_run.ps1` (er145_run.ps1 plus `-Vu1 <folder>` and `-Vu1Frames N`).

One bug was found and fixed during the card: the recorder wrote the micro memory image only when the code generation
had changed since the previous run, so a capture armed after boot had none (the first save-room capture,
`vu1_20261126_161700_1`, is unusable and was left out). Now a capture's first run always records it.

### 29.2 The game is unchanged with the capture off

- ER-145's proof matrix rerun with `er142_gs_replay` linked against the patched `ps2_runtime`: 26 settings x 10 GS
  captures x 3 replays, every summary line identical to ER-145's references apart from the timings
  (`C:\rs\recomp\work_er257\logs\sum_fin_*.txt`, compared with `work_er145\logs\sum_fin_*.txt`).
- With `PS2X_VU1_CAPTURE` unset the hooks cost one test of a plain `bool` per VU1 run, per XGKICK submit and per
  VIF1 `MPG`. LuciDin saw no change from earlier builds while playing (run 1, with the capture on).

### 29.3 Live runs (LuciDin drove; card 2 = `p.ps2`, muted, secondary monitor, console hidden)

| Run | Route | Captures (`E:\Claude\Project Ringsmith\captures\vu1\`) |
|---|---|---|
| 1 (16:15) | boot, CONTINUE, save room | `vu1_20261126_161700_1` (save room; no micro memory image: the bug above) |
| 2 (16:34) | boot, CONTINUE, save room, cave corridor | `vu1_20261126_163429_1` (save room), `_163454_2` and `_163524_3` (corridor) |
| 3 (16:45) | boot, NEWGAME, opening cutscene | `vu1_20261126_164622_1` (cutscene, heavy part) |

**Q1 (upload identity): yes.** In every run the seven uploads came at boot (VBlank tick 0, before the first VU1
run), in ER-102's order 0x1000, 0x0000, 0x0000, 0x2000, 0x1000, 0x0000, 0x3000, each with exactly the SHA-256 of
one `.vudata` copy (`421c703c...`, `1047e850...`, `8b3e705f...`, `308dc425...`; design section 1). The VIF data
was a DMA copy (not a pointer into RDRAM); the same bytes sit in RDRAM exactly once each, at the `.vudata` load
addresses 0x00352EB0 / 0x00353420 / 0x003527A0 / 0x00353900. No later change of micro memory (by `MPG` or EE stores)
was seen in any of the three runs.

**Q2: programs 0x0000 and 0x3000 never ran** in the scenes covered: 23 ten-second statistics windows over the three
runs list only 0x1000 and 0x2000. The captures' entry pcs are only 0x1000 / 0x1528 (`MSCAL` / `MSCNT`) and
0x2000 / 0x26D0. The cutscene ran 0x1000 only. Not covered: combat, menus, world map, later areas.

### 29.4 Replays: 0 differences; runs, cycles and ms per program (Q3)

Every run of the four good captures (29,185 runs) replays to its live exit state, data memory and packets, 3 passes
each, in **4 builds (as shipped, LTCG, AVX2, LTCG + AVX2) x 3 `PS2X_SPEEDUPS` modes (1, 0, check)**: 0 differences,
0 ER-104 check violations (`C:\rs\recomp\work_er257\logs\variants.txt`). So the interpreter gives the same bits
under LTCG and AVX2 (the interpreter half of ER-145's question).

Per program (as-shipped build, replay ms = mean of 3 passes over the 5 captured frames; live ms from the capture):

| Scene | Program, entry | Runs per frame | Cycles per run (min-max) | Replay us per run | Replay ms per frame |
|---|---|---|---|---|---|
| Save room | 0x1000 MSCAL | 13 | 835 (345-939) | 104.7 | 1.36 |
| | 0x1000 MSCNT | 513 | 416 (142-967) | 48.6 | 24.9 |
| | 0x2000 MSCAL | 1 | 795 | 117.1 | 0.12 |
| | 0x2000 MSCNT | 113 | 592 (170-2,621) | 66.7 | 7.53 |
| Cave corridor | 0x1000 MSCAL | 16 | 828 (213-1,467) | 105.4 | 1.69 |
| | 0x1000 MSCNT | 1,358 | 451 (142-2,023) | 53.8 | 73.1 |
| | 0x2000 MSCAL | 1 | 795 | 121.1 | 0.12 |
| | 0x2000 MSCNT | 113 | 592 (170-2,621) | 66.2 | 7.48 |
| NEWGAME cutscene | 0x1000 MSCAL | 86 | 522 (180-2,061) | 66.6 | 5.73 |
| | 0x1000 MSCNT | 2,135 | 521 (142-2,023) | 62.2 | 132.7 |

| Scene | Runs per frame | VU cycles per frame | PATH1 packets per frame (KiB) | VU1 ms per frame, live / replay |
|---|---|---|---|---|
| Save room | 640 | 292,038 | 1,280 (404.5) | 34.7 / 33.7 |
| Cave corridor | 1,488 | 692,771 | 2,976 (988.0) | 82.9 / 82.8 |
| NEWGAME cutscene, heavy part | 2,221 | 1,156,949 | 4,442 (1,676.6) | 139.7 / 136.0 |

- Q3: ER-104's "about 640 runs per frame" is the save room; the "about 250" estimate from its XGKICK rate does not
  hold. Every run sends exactly two packets. The statistics lines agree with the captures (save room 640.0, corridor
  1,488-1,619, cutscene 2,205-2,251 runs per frame).
- At about 0.12 us per VU cycle the interpreter needs about 34 ms per frame in the save room, 83 in the corridor and
  136-140 in the cutscene: VU1 alone is 2x / 5x / 8x the 16.7 ms budget (design section 7's figures, now measured).
- Passes per run were not counted; a cycle-model estimate (about 10-14 for the mean run) is **Unconfirmed**.

Replay time per build (median pass, ms; save room / corridor / cutscene; `PS2X_SPEEDUPS=1`):

| Build | Save room | Corridor (capture 2) | Cutscene |
|---|---|---|---|
| As shipped | 168.5 | 414.0 | 680.0 |
| LTCG | 151.3 (-10%) | 362.8 (-12%) | 607.3 (-11%) |
| AVX2 | 170.6 (+1%) | 399.0 (-4%) | 683.6 (+1%) |
| LTCG + AVX2 | 153.7 | 370.5 | 612.6 |
| As shipped, `PS2X_SPEEDUPS=0` | 221.6 | 531.0 | 864.4 |

LTCG makes the VU1 interpreter about 10-12% faster with identical results. Whether LTCG goes on in
`build_game.bat` is LuciDin's ruling (design Q7), weighing ER-254's 12% slower FromSoftware logo on the GS side.

### 29.5 Not verified / Unconfirmed

- Scenes outside boot / title / save room / cave corridor / NEWGAME cutscene (combat, menus, world map, later areas):
  Q1 and Q2 hold only for the scenes run.
- The capture's rare paths: a run that hits the 65,536-cycle budget, an XGKICK error, `MSCNT` after an abnormal
  stop, a micro memory change inside a capture, `PS2X_VU1_CAPTURE_AT` and captures longer than 5 frames: none
  occurred or were tried.
- Live host ms per run includes a few `steady_clock` reads; the per-run timing while recording also includes the
  packet copy. The replay figures are the clean ones.
- Passes per run (Unconfirmed estimate above); what each program draws (design section 1's readings stay
  Unconfirmed).
- The LTCG / AVX2 game exes were not run live (only the replay tool was built with those options).

## 30. ER-258: VU1 recompiler runtime and shared exact helpers (ER-139's build card 2) (Fri 27 Nov 2026)

Written by ER-258 (Opus 5.5, high), Fri 27 Nov 2026, 14:37-15:30 Eastern. ER-139's design (section 28,
`docs/vu1_recomp_design.md`) asked for the runtime side of the VU1 recompiler and the exact helpers before the
generator (its card "ER-139b"). Change: the twenty-second local patch `er139_vu1_recomp_rt.patch` (as-shipped
path, no result change; `PS2X_VU1_RECOMP` unset = the interpreter only); how it works and the API for ER-259:
`tools/recomp/ER-139_vu1_recomp_rt.md`. **Short answer: the interpreter's exact arithmetic now lives in one shared
header that the interpreter itself calls (LuciDin's ruling on design Q6); every helper equals a frozen copy of the
original code (27.6 million cases, 0 differences) and the interpreter still replays ER-257's 29,185 runs exactly
(and about 20% faster); the runtime (registry, dispatch, bail-out, check mode) passes every test with a
hand-translated program; the phase-1 benchmark gives 5.0x on the vertex loop's op mix: go for ER-259.**

### 30.1 What was built

- `src/lib/vu/ps2_vu1_exact.h` (`vu1x`, Unofficial): FMAC values and exact results (one template per form and
  operand source, specialised at compile time; a run-time dispatcher for the interpreter), lane / MAC / status flags,
  product-sum sticky bits, the commit merges, CLIP, MAX / MINI / ABS / ITOF / FTOI, FDIV and the 13 EFU values,
  integer ALU, LSU addresses, branch targets, R, GIF tag sizes.
- **The interpreter calls them** (ruling: LuciDin, Fri 27 Nov 2026, about 14:40 Eastern, "Yes, shared"): the FMAC
  chain of six members became one `execFmac`; the other ops call the value helpers; only the operands an op reads
  are normalised (the original normalised all twelve lanes plus Q and I for every upper op; unread ones never
  mattered). No data member changed: ER-257's capture format and `er139::kVersion` stay.
- `include/runtime/ps2_vu1_recomp.h` + `src/lib/vu/ps2_vu1_recomp.cpp` (`vu1rc`, Unofficial): program registry
  (window bytes, entry pcs, a per-pair decode summary checked against the interpreter's `decodeInstructionPair` at
  registration), dispatch inside `VU1Interpreter::run` (its loop moved unchanged into `runLoop`), the bail-out
  materialisation API, `PS2X_VU1_RECOMP` = 0 / 1 / check (unset = 0 until LuciDin's yes, design Q8; the design text
  had "unset = on"), `PS2X_VU1_RECOMP_PROGRAMS`, `PS2X_VU1_RECOMP_DUMP`, the `src/runner_vu1/` CMake glob.
- Tests: `ps2xTest/src/ps2_vu1_exact_tests.cpp`, `ps2_vu1_recomp_tests.cpp`, `ps2_vu1_bench.cpp`, run by the new
  target `er139_vu1_tests` (`tools/recomp/build_vu1_tests.bat`: the game's own runtime flags).

### 30.2 Proofs

| Proof | Result |
|---|---|
| T1: every helper against a frozen copy of the original bodies (edge values: zeros, denormals, smallest normals, max floats, infinities, NaNs, products that under- / overflow, cancelling operands; all codes, dest masks and bc lanes) | FMAC plain 2,160,000 and ACC group 2,160,000 cases, other upper ops and the kind table 1,320,124, scalar / lower 22,000,016: **0 differences** |
| T2: the real interpreter, one op per three-pair program, against the reference | every upper op 144,000 programs, the lower ops 84,000: **0 differences**, both on the untouched interpreter (stage 1, which validates the reference) and after the interpreter moved onto the helpers |
| Upstream's VU1 tests (`ps2_vu1_tests.cpp`, 40 tests) | 39 pass; "MSCAL can start a VU1 XGKICK program and update GS VRAM" fails **before and after** this patch (pre-existing, not chased; a guess: ER-141's GS thread, **Unconfirmed**) |
| ER-257's 4 good captures (29,185 runs, 3 passes) through `er139_vu1_replay` | **0 differences with `PS2X_VU1_RECOMP` = 0, 1 and check**; check mode compared 87,555 runs: 0 mismatches, 0 bookkeeping-only |
| Runtime tests with a hand-translated program (a synthetic program, ours) | it ends the run itself; bails out at a block start, before an XGKICK, at the cycle budget (4 and 2 cycles): **800 runs each, every interpreter field (bookkeeping included), data memory and packets equal to the pure interpreter** |
| Check mode | a correct program: 0 mismatches; a program with one wrong bit: 1 mismatch named (`state.vf`); nothing registered: 400 runs, 0 |
| Registration decode check | a summary with one wrong latency is refused (`pair 0x0008 decodes differently (upper.latency)`), the right one accepted |
| Fall-backs | a changed window and an MSCNT resume after a budget stop are interpreted, each logged once with its reason |
| ER-145's GS replay matrix (26 settings x 10 captures x 3, `er142_gs_replay` linked against the patched runtime) | **every summary line identical** to ER-257's references apart from the timings (run before the last one-line change of `ps2_vu1_recomp.cpp`, which no GS path calls) |
| The game exe | builds and links (`build_game.bat`); **not run** (no live run was needed) |

### 30.3 Speed

Replay median pass, ms (save room / corridor capture 2 / corridor capture 3 / cutscene; quiet machine; as-shipped
build):

| Build | Save room | Corridor 2 | Corridor 3 | Cutscene |
|---|---|---|---|---|
| ER-257's interpreter (spike 29.4) | 168.5 | 414.0 | - | 680.0 |
| ER-258, `PS2X_VU1_RECOMP=0` | 136.8 | 330.4 | 327.2 | 548.0 |
| ER-258, `PS2X_VU1_RECOMP=1` (nothing registered) | 138.2 | 331.7 | 329.2 | 550.8 |
| ER-258, `PS2X_VU1_RECOMP=check` | 312.9 | 745.3 | 739.4 | 1,397.3 |

The interpreter on the shared helpers is about 19-20% faster than ER-257's (it skips normalising operands no op
reads). Switch 1 with nothing registered costs under 1%; check mode about 2.3x (two interpreters per run).

**Phase-1 benchmark (go / no-go).** A synthetic 27-pair block with exactly the op-class and lane mix of program
0x1000's vertex loop (counted from ER-139's local listing: 18 FMAC ops, 2 MAX, 2 MINI, 3 CLIP, FTOI4, FTOI0; lower
4 NOP, DIV, MTIR, FCAND, 3 SQ, 4 LQ, ISW, 5 IOR, IADD, IAND, 3 IADDIU, ISUBIU and the loop branch), registers chosen
so it never stalls, run 60 times unrolled (1,622 pairs). The interpreter runs it as a VU1 program; a straight-line
kernel runs it calling the shared helpers with every op, source and lane mask fixed at compile time (phase 1's code
shape). The kernel's end state equals the interpreter's (registers, ACC, VI, Q, MAC, status, clip, data).
Best of 5 x 1,200 runs: **interpreter 132.1 ns per pair, kernel 26.4 ns per pair: 5.0x** (design section 7
estimated 4.3-5.9x). **Go for ER-259.** Not in the kernel, so the real factor will be lower (**Unconfirmed**): the
cycle counter and budget check per block, pending values copied at their commit points, the XGKICK copy and the GS
frontend's share under it (about 5% of VU1 time, design section 7), stalls and the epilogue. The real programs
cost the interpreter about 95 ns per VU cycle in the replays (the XGKICK tail cycles are cheaper than pairs), so
the corridor's VU1 time would go from about 66 ms per frame (replay) to about 13-17 ms if the factor holds at 4-5x
(**Unconfirmed**).

### 30.4 Files

- Recomp: `patches/er139_vu1_recomp_rt.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 22,
  `tools/recomp/ER-139_vu1_recomp_rt.md`, `tools/recomp/build_vu1_tests.bat`, this section, the design doc.
- Scratch (outside git): `C:\rs\recomp\work_er258\` (pre / a / b trees, scripts, logs, bin).

### 30.5 Not verified / Unconfirmed / Unofficial

- No translated game program exists yet: the dispatch, bail-out and check mode are proven with a synthetic
  hand-translated program; the replays only prove the fall-back path (everything interpreted).
- The phase-1 factor is a micro-benchmark on a synthetic block with the vertex loop's mix, not ER-259's code
  (**Unconfirmed** until ER-259 measures it).
- The game exe with the patch was built, not run; upstream's `ps2x_tests` (where the new tests are also registered)
  was not built; the LTCG / AVX2 variants were not rebuilt with this patch.
- The pre-existing upstream test failure ("MSCAL ... GS VRAM") was not investigated.
- Names `vu1x`, `vu1rc`, `FmacForm`, `FmacSrc`, `execFmac`, `runLoop`, `Ctx`, "bookkeeping" are **Unofficial**.

## 31. ER-259: the VU1 generator and the game's two VU1 programs (ER-139's build card 3) (Fri 27 - Sat 28 Nov 2026)

Written by ER-259 (Opus 5.5, high), Fri 27 Nov 2026 16:16 Eastern to Sat 28 Nov 2026 04:30 Eastern. ER-139's design
(section 28, `docs/vu1_recomp_design.md`) asked for the generator and the translated programs last (its card
"ER-139c"). Change: the generator `tools/recomp/vu1recomp/` and the twenty-third local patch
`er139_vu1_recomp_gen.patch`; how it works: `tools/recomp/ER-139_vu1_recomp.md`. **Short answer: the game's two VU1
programs (0x1000, 0x2000) now run as generated C++ that equals the interpreter in every field at every pair boundary
(bookkeeping included); 0 differences in every replay and every live compare; live VU1 3.3-3.5x faster: the save room
goes from 27 to 56-60 FPS, the cave corridor from 12 to 30, the beach from 8-10 to 20. LuciDin said yes to default on
(Sat 28 Nov 2026, about 04:20 Eastern): `PS2X_VU1_RECOMP` unset now runs the generated code, `0` the interpreter.**

### 31.1 What was built

- The generator (Python, standard library): the interpreter's pair decode transcribed (`decode.py`, checked pair by
  pair against the interpreter at registration), a static walk of `runLoop` keyed by (block, scheduler state) and the
  C++ emitter (`gen.py`). Program 0x1000: 9 block specialisations (its vertex loop's flag-queue slots rotate every
  second pass, so three copies of the loop), 0x2000: 7. The generated files (`vu1gen_1000.cpp`, `vu1gen_2000.cpp`,
  `vu1_register.cpp`; about 8,600 lines) are game-derived and stay outside git in
  `game_build\ps2xRuntime\src\runner_vu1`; `tools/recomp/build_game.bat` regenerates them before every game build
  (unchanged files are not rewritten).
- **Decided first (no ruling needed): the bookkeeping stays exact.** Ready cycles, latest-write marks, the write
  sequence, ER-104's commit hint, the EFU resource, the working clip, the last upper word and the old-VI backup are
  written once per stretch of pairs; queue entries use the interpreter's own slot layout, so a bail-out fills the very
  same slots. Check mode and the replays compare every field, none relaxed.
- XGKICK runs through the interpreter's own `progressXgkick`, caught up before each store that commits while a packet
  is in flight; a pre-scan of the packet's GIF tags gives its size (the second XGKICK's wait is computed) and refuses
  a packet the interpreter would stop on.
- Patch 23: the runtime calls the generated code needs (`Ctx::book()`, slot-exact `put*`, `xgkickCycles`,
  `xgkickScan`), the `ps2_runner_vu1` object library (`/Ob2`, no unity build, no precompiled header, `#pragma
  fenv_access (on)` per file, LTCG / AVX2 options mirrored), `er139_vu1_replay --budget N`, and (after LuciDin's yes)
  the switch's default: unset = on. No interpreter file changed.

### 31.2 Offline proofs

| Proof | Result |
|---|---|
| ER-257's 4 captures (29,185 runs, 3 passes) through `er139_vu1_replay` | **0 differences with `PS2X_VU1_RECOMP` = 0, 1 and check**; mode 1: every run translated and ended in the generated code (0 bail-outs, 0 second-XGKICK waits); check: 87,555 runs compared, 0 mismatches, 0 bookkeeping-only |
| Forced bail-outs (`--debug-bail` build, one random pair boundary per run, 8 seeds x 29,185 runs) | **0 differences** (about 116,000 bail-outs, every boundary of both programs hit many times); a first round found that bail-outs in a branch or E-bit delay slot did not set `branchPending` / `ebit` (fixed; no real bail-out path sat there); also in check mode: 0 mismatches |
| Budget stops (`--budget` 2, 3, 37, 38, 39, 101, 250, 333, 450, 601, 900; check mode) | **0 mismatches, 0 bookkeeping-only**; a first round found ER-104's commit hint wrong when the bail-out lands on the budget end (runLoop exits before a commit pass): the stub now writes the exact hint |
| Registration decode check | both programs accepted (every pair's decode equal to the interpreter's) |
| ER-145's GS replay matrix (26 settings x 10 captures x 3) | **every summary line identical** to ER-258's apart from the timings |

Replay median pass, ms (quiet machine, as-shipped build; interpreter = `PS2X_VU1_RECOMP=0`):

| Capture | Interpreter | Generated | Factor | us per run, 0x1000 MSCNT / 0x2000 MSCNT |
|---|---|---|---|---|
| Save room | 138.0 | 36.1 | 3.8x | 39.5 -> 11.0 / 54.6 -> 11.0 |
| Cave corridor (capture 2) | 333.6 | 92.5 | 3.6x | 43.4 -> 12.2 / 55.3 -> 11.1 |
| Cave corridor (capture 3) | 330.3 | 89.7 | 3.7x | |
| NEWGAME cutscene | 552.7 | 154.2 | 3.6x | 49.7 -> 13.8 / - |

The design estimated 4.3-5.9x and ER-258's kernel 5.0x; the cycle bookkeeping, the XGKICK copy and the GS frontend
under it keep the real factor at 3.6-3.8x (4.9x on 0x2000's runs). Check mode costs about 1.6x the interpreter.

### 31.3 Live runs (Fri 27 - Sat 28 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes; LuciDin drove; run tables per handoff item 7)

| Run | Start | Switch | Route | Result |
|---|---|---|---|---|
| 1 | Fri 18:30 | check | boot, NEWGAME | the cutscene froze (LuciDin closed it at 145 s); no mismatch line; not chased (relaunched as LuciDin asked) |
| 1b | Fri 18:33 | check | boot, logos, FMV, title, NEWGAME, both cutscene parts, into gameplay | **13,434,880 runs compared, 0 mismatches, 0 bookkeeping-only**, every run translated; stopped by the script at 1,500 s |
| 2 | Sat 01:16 | check | CONTINUE, save room, cave corridor, beach, a second cave entrance (area load) | **2,621,440 runs compared, 0 mismatches**; combat skipped (too slow in check mode), camera turn / pause menu not done |
| 3 | Sat 04:05 | 0 | the opening FMV froze (ER-136, known): killed by PID, relaunched | - |
| 3b | Sat 04:09 | 0 (interpreter) + VU1 statistics | save room, corridor, beach (standing) | baseline below |
| 4 | Sat 04:14 | 1 + statistics + F9 captures | save room, corridor, beach, combat (3 captures of 10 frames) | speed below; the 3 combat captures (38,065 runs) replay through the interpreter with **0 differences** (check: 0 mismatches) |
| 5 | Sat 04:20 | unset (the new default) + statistics + F9 captures | beach: camera turn, pause menu open (3 captures) | beach at the generated code's speed (27.5-30.3 ms), so unset = on works; the 3 captures (57,060 runs) replay through the interpreter with **0 differences** |

The live counters `[er259] vu1gen ...` are printed at exit only, and closing the game window does not run the exit
handlers (also true of ER-258's summary line); the periodic check summaries and the captures carry the results.

Speed, live (ER-257's statistics lines: frames and VU1 host ms per 10 s window; frames are DISPFB1 changes):

| Scene | Interpreter (run 3b) | Generated (run 4) | VU1 factor |
|---|---|---|---|
| Save room | 26.8-27.8 FPS, VU1 27.5 ms / frame | **56.4-60.0 FPS**, 7.8 ms / frame | 3.5x |
| Cave corridor | 12.0 FPS, 65.0-72.8 ms | **30.0 FPS**, 19.1-19.5 ms | 3.4x |
| Beach | 8.2-10.0 FPS, 89.4-102.2 ms | **20.0 FPS**, 30.6-30.8 ms | 3.3x |

The save room reaches 60 FPS (design section 7's prediction for phase 1). The corridor and beach now step at 30 and
20 FPS: VU1 is no longer the whole frame there (the GS thread, 18.9 / 27.1 ms in spike 25.4, and the rest of the game
thread now matter; not profiled here). The interpreter in run 3b is faster than ER-257's (27.5 vs 34.7 ms in the save
room): ER-258's shared helpers.

### 31.4 Q4, Q2 and the scenes

- Q4 (does the second XGKICK wait, does a store hit a packet in flight): **neither happened** in the 29,185 replayed
  runs (0 waits, 0 overlap bail-outs); the live runs did not print the counters (above). Unconfirmed for other scenes.
- Q2: only 0x1000 and 0x2000 ran in every scene covered, combat and the pause menu included; 0x0000 / 0x3000 stay
  interpreted (not translated).
- **Found on the way, not from this card:** the beach draws garbled polygons in every port run (interpreter and
  generated code alike, so As-Shipped port behaviour); LuciDin: it draws clean on PCSX2 and on the console. A GS-side
  follow-up.

### 31.5 Files

- Recomp: `tools/recomp/vu1recomp/` (`__main__.py`, `decode.py`, `gen.py`), `tools/recomp/ER-139_vu1_recomp.md`,
  `tools/recomp/build_game.bat` (regeneration step), `patches/er139_vu1_recomp_gen.patch` (+ `C:\rs\recomp\patches\`),
  `patches/README.md` row 23, this section, the design doc, a line in `tools/recomp/ER-139_vu1_recomp_rt.md`.
- Outside git: the generated code (`game_build\ps2xRuntime\src\runner_vu1\`), scratch `C:\rs\recomp\work_er259\`
  (pre / a / b trees, generated release and debug sets, scripts, logs, bin), run script
  `C:\rs\recomp\scripts\er259_run.ps1`, logs `C:\rs\recomp\er259_r*`, shots `C:\rs\recomp\shots\er259_r*`, captures
  `E:\Claude\Project Ringsmith\captures\vu1\er259\` (6 captures, about 1.2 GB).

### 31.6 Not verified / Unconfirmed / Unofficial

- Scenes outside the runs (world map, later areas, other menus); 0x0000 / 0x3000 untranslated.
- The camera turn, the pause menu and combat were compared through F9 captures replayed offline (the same data, not
  check mode live).
- The LTCG / AVX2 builds of the generated code were not built (the object library mirrors the options); LTCG stays
  LuciDin's ruling with ER-254.
- Game-thread busy ms per frame was not measured (no temporary counters); FPS and VU1 ms come from the statistics.
- The beach garbling's cause; the run 1 cutscene freeze (not chased, LuciDin relaunched).
- Names `vu1gen`, `segment`, `stub`, `Book`, `put*` are **Unofficial**.

## 32. ER-272: where the frame goes after the VU1 recompiler (Sat 28 Nov 2026)

Written by ER-272 (Opus 5.5, medium), Sat 28 Nov 2026, 04:33 to 05:23 Eastern. Question: with the VU1
recompiler on by default (spike 31), what bounds the corridor (30 FPS), the beach (20 FPS) and the NEWGAME cutscene,
and which speed lever comes next? **Short answer: the game thread is still the bound in every standing gameplay
spot, and three quarters of it is the translated VU1 code (over half of that in the exact FMAC / flag helpers); the
GS thread (93-98% rasteriser) is the second gate, and it is already the bound in the cutscene's heavier part and in
one beach view. 60 FPS in the corridor needs both sides cut (game thread 25.4 -> 16.7 ms, GS thread 20.2 -> 16.7 ms).
Next: ER-260 (VU1 fast paths), then a parallel GS (ER-252, or ER-144 if its design is near), with LTCG (ER-254) as
the cheap step between.**

### 32.1 Method

- **Build.** The as-shipped default (`game_build` with the patch set of Recomp 9f75abf: VU1 recompiler on, GS thread
  on, ER-143 rasteriser, ER-145 presenter), plus temporary counters (`C:\rs\recomp\work_er272\scripts\er272_stats.h`,
  inserted and removed by `er272_diag.py`; outside git, removed before the final build: the four touched sources
  match their pre-diag MD5s and the rebuilt exe holds no `ER272D` string).
- **Counters** (ER-143's, re-made; once a second, `PS2X_ER272_STATS=1`): frames (DISPFB1 changes at VBlanks),
  game-thread busy ms per frame = (wall - time in `EeScheduler::waitForEvent`) / frames, the StoreImage drain
  (ER-141's readback sync point); new: the GS ring's space and lag waits, and VU1 host time per run split into the
  translated part (`vu1rc::detail::beforeLoop`) and the interpreter loop after it (fallback or bail-out); ER-141's
  own GS-thread busy counter (it counts the short spin before each sleep, so it overstates a little).
- **Sampler** (ER-104's `er104_sampler`, 250 Hz, GameThread and GsThread, 5 s windows) in separate runs of the same
  route, because a stack walk suspends the thread (FPS from sampled runs are not valid; shares are). Samples are put
  in subsystems by `er272_split.py` (outside git, beside the counters): waits first, by any frame on the stack
  (`waitForEvent`, the StoreImage drain, `Worker::waitConsumed`), then by the innermost frame that names a
  subsystem; C runtime calls (`fabs`, `dsign`, `expf`, `memmove`) count for their nearest named caller.
- **Combining** (`er272_table.py`): counter medians from the unsampled runs, split further by the sampled run's
  shares in the same spot. The VU1 counter includes the XGKICK path (packet copy, GIF arbiter, GS frontend, ring
  write: PATH1 runs inside the VU1 run), split off by the sampler's share. The rest of the game thread
  (busy - VU1 - waits) is split by the sampler's shares of VIF1 / DMA, EE (recompiled code, EE memory access,
  scheduler, HLE), IOP and other. The GS thread's busy ms is split by its non-sleep sample shares.
- **Runs** (Sat 28 Nov 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`;
  LuciDin's yes for each; LuciDin drove; run tables per handoff item 7):

| Run | Start | Kind | Route | Result |
|---|---|---|---|---|
| 1 | 04:55 | counters | CONTINUE, save room, cave corridor, beach (standing 30 s each) | 175 one-second lines; closed by LuciDin at about 180 s |
| 2 | about 04:58 | counters + sampler | the same route | 68,079 samples over 145 s (save room windows 4-8, corridor 10-16, beach 19-27) |
| 3 | 05:03 | counters | NEWGAME, opening story, in-game cutscene (all parts, no input) | 420 s, killed by PID; LuciDin: the last 20 FPS stretch is still the cutscene |
| 4 | 05:11 | counters + sampler | the same | 67,096 samples (first part windows 31-36, heavier 38-54, later 61-69) |

### 32.2 The split per frame (ms per game frame, medians; FPS from the unsampled runs)

| Spot | FPS | Game thread busy | VU1 compute (translated) | VU1 XGKICK / GIF / ring write | VU1 interpreter fallback | VIF1 / DMA | EE (code, memory, scheduler, HLE) | IOP | Wait: StoreImage drain | Wait: ring full / lag | Other | GS thread busy | GS rasteriser | GS uploads / CLUT / cache | GS presenter latch | GS other |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Save room, standing | 59.9 | **12.9** | 7.0 | 0.7 | 0.01 | 0.7 | 1.1 | 0.8 | 2.5 | 0.0 | 0.1 | **12.4** | 12.2 | 0.0 | 0.1 | 0.1 |
| Cave corridor, standing | 30.0 | **25.4** | 17.4 | 1.9 | 0.02 | 1.4 | 2.0 | 0.8 | 1.8 | 0.0 | 0.2 | **20.2** | 19.6 | 0.1 | 0.3 | 0.2 |
| Beach, standing (run 1's first view) | 20.0 | **36.5** | 27.1 | 3.4 | 0.02 | 2.1 | 1.7 | 0.3 | 1.6 | 0.0 | 0.3 | **24.1** | 22.6 | 0.2 | 0.6 | 0.6 |
| Beach, a later view (run 1, t = 159-169 s) | 19.2 | **43.4** | 23.9 | 3.0 | 0.01 | 2.0 | 1.6 | 0.3 | 12.3 | 0.0 | 0.3 | **36.6** | 34.4 | 0.4 | 0.9 | 1.0 |
| NEWGAME cutscene, first part | 19.0 | **46.5** | 29.4 | 4.6 | 0.02 | 2.6 | 3.8 | 1.1 | 4.3 | 0.0 | 0.6 | **35.2** | 31.9 | 0.2 | 0.3 | 2.8 |
| NEWGAME cutscene, heavier part | 16.0 | **53.6** | 24.1 | 3.2 | 0.01 | 2.3 | 5.5 | 1.7 | 16.0 | 0.0 | 0.6 | **52.1** | 49.3 | 0.2 | 0.3 | 2.3 |
| NEWGAME cutscene, later part | 20.0 | **37.9** | 24.2 | 3.1 | 0.01 | 2.3 | 4.8 | 1.3 | 1.6 | 0.0 | 0.5 | **30.9** | 28.8 | 0.3 | 0.2 | 1.5 |

(The opening story runs at 60 FPS with no VU1 work and about 4 ms of GS thread per frame.)

Reading it:

- **The game paces itself to VBlank** (60 / 30 / 20 FPS steps), so a frame costs about max(game thread, GS thread)
  rounded up to the next 16.7 ms step. Where the GS thread is the larger side (the cutscene's heavier part, the
  later beach view), the game thread shows it as a long **StoreImage drain** (12-16 ms): it waits at the
  once-per-frame readback for the GS thread to catch up. Ring-full and lag waits were 0 everywhere.
- **VU1 is 73-82% of the game thread's work** where the game thread is the bound. The interpreter fallback is
  negligible (0.01-0.02 ms: 0x1000 / 0x2000 are translated, as ER-259 found).
- **Inside the translated VU1 code** (sampler, gameplay): about 37-43% the generated body, 41-46% the exact
  arithmetic helpers (`vu1x::fmac<N,M>`, `normalizeOperand`, `ftoi`, with calls into the C runtime's `fabs` and
  `dsign` that are not inlined: about 4% of the game thread in the corridor), 12.5-14% flags and status
  (`fmacMacStatus`, `statusAfterFmac`). These two helper groups are what ER-260's fast flag paths and SIMD lanes
  target.
- **The GS thread is the rasteriser** (93-98% of its work): `Er143DrawTriangle<19>` alone is 19% of the GS thread's
  samples in gameplay and 41% in the cutscene, then `Er143DrawTriangle<0>`, `combineTexture`,
  `Er143DrawSprite<255>`; `expf` is called inside the triangle path (0.7-1.3%). Uploads, CLUT, the texture page
  cache and the presenter latch together are under 1.5 ms per frame.
- **EE side** (recompiled code, memory access, scheduler, HLE) is 1.1-5.5 ms; no single function is large: the
  largest in gameplay is `func_001082A0` (1.7% of game-thread samples); in the cutscene `func_00104D48` (3.0%),
  `func_00104478` (1.4%), `func_001082A0` (1.3%), `func_0010B188` (1.1%) (address names; roles not read). IOP is
  0.3-1.7 ms, VIF1 0.7-2.6 ms.

### 32.3 The next levers, ranked (estimates are Unconfirmed until measured)

What each spot needs for its next VBlank step: the corridor at 60 FPS needs the game thread -8.7 ms **and** the GS
thread -3.5 ms; the beach at 30 FPS needs the game thread -3.2 ms (first view) and the GS thread -3.3 ms (later
view), and 60 FPS about -20 ms on both; the cutscene's heavier part at 20 FPS needs the GS thread under 50 ms, and at
30 FPS both threads under 33 ms (the game thread's own work there, without the drain, is about 37 ms).

| Rank | Lever | Side | What it attacks (ms per frame: corridor / beach / cutscene heavier) | Estimate (Unconfirmed) | Effect on the steps |
|---|---|---|---|---|---|
| 1 | **ER-260: VU1 fast flag paths + SIMD lanes**, exact, proven by check mode and the replays | game thread | VU1 compute 17.4 / 27.1 / 24.1; the helpers (arithmetic 41-46%, flags 13%) are its target | helpers 2-3x faster -> VU1 compute 1.5-2x faster: -6 to -9 / -9 to -14 / -8 to -12 ms | the beach's first view to 30 FPS; the corridor's game thread to about 16-19 ms (60 then also needs the GS side); the cutscene's later part to 30 if the GS side fits |
| 2 | **Parallel GS**: ER-252 (band-parallel CPU rasteriser, exact) or ER-144 (exact compute-shader GS, decided 25 Nov) | GS thread | rasteriser 19.6 / 22.6-34.4 / 49.3 | ER-252 with 4 bands: 2-3x on the rasteriser (barriers lower it; ER-252 counts them first): -10 to -13 / -11 to -23 / -25 to -33 ms. ER-144: the rasteriser leaves the CPU (the largest gain; very large work; design not started) | the cutscene's heavier part and the later beach view stop being GS-bound; with rank 1 the corridor comes to the 60 FPS budget on both sides (about 16-19 and 7-10 ms: still marginal on the game thread) |
| 3 | **LTCG for the runtime** (ER-254; LuciDin's ruling) | both | cross-file inlining of the helpers (the `fabs` / `dsign` calls, `normalizeOperand`) | 5-12% of the game thread (ER-257: the VU1 interpreter replay 10-12% faster); unknown on the generated code and on the GS thread (ER-145: the logo replay 12% slower) | about -1.5 to -3 ms in the corridor; may tip the beach's first view to 30 FPS alone |
| 4 | **XGKICK / ring write path** (new): the PATH1 packet copy, the GIF arbiter's packet vectors (heap allocations and frees seen under `GifArbiter::drain` and the VU1 path) and the ring write | game thread | 1.9 / 3.4 / 3.2 (4.6 in the cutscene's first part) | -1 to -2 ms (fewer copies and allocations; the same bytes in the same order) | small; helps the corridor reach 16.7 ms together with rank 1 |
| 5 | EE-side hot spots (`func_00104D48`, `func_001082A0`, `func_00104478`, `func_0010B188`) and the IOP | game thread | EE 2.0 / 1.7 / 5.5, IOP 0.8 / 0.3 / 1.7 | under 1-2 ms each; no single function is worth a card now | none alone |
| - | The StoreImage drain | - | 1.6-2.5 ms in steady scenes, 12-16 ms when GS-bound | a real sync point (the game reads 128 bytes back each frame): it shrinks with rank 2, not on its own | - |

Order: rank 1 first (it is the bound in four of the seven spots, and the corridor's larger gap); the ER-144 design
can run beside it (a design holds no build slot), and its timeline decides ER-252 against ER-144 for rank 2 (ER-252
is smaller and could land first, but ER-144 makes it moot); rank 3 is a cheap ruling plus a replay check and can go
between them; rank 4 is a small card after rank 1 (the copy and the compute share the same run).

### 32.4 Files

- Outside git (temporary or game-derived): `C:\rs\recomp\work_er272\` (`scripts\er272_stats.h`, `er272_diag.py`,
  `er272_run.ps1`, `er272_parse.py`, `er272_split.py`, `er272_table.py`; `logs\r1_*` to `r4_*` with the sample
  files, the per-second tables `r1_table.txt` / `r3_table.txt` and `split_table.md`; `shots\`).
- `game_build` is as shipped (counters removed, rebuilt; no `ER272D` string in the exe).

### 32.5 Not verified / Unconfirmed

- Every lever estimate in 32.3 is **Unconfirmed** (no lever was tried); ER-252's barrier rate is not measured.
- Spot boundaries in the sampled runs were read from the FPS timeline (5 s windows), not marked live; the beach's
  later view (run 1, t = 159-169 s) has no sampled counterpart of its own (its split uses run 2's beach windows).
- The GS-thread busy counter includes its short spin before each sleep (overstates a little, ER-141).
- Combat, menus, the world map and other areas were not profiled; the presenter (main thread) was not sampled.
- The final as-shipped build was rebuilt but not run live (its sources match the pre-diag checksums).
- Function names in 32.2 are address names; their roles were not read.

## 33. ER-270: the garbled distant scenery at the beach (Sat 28 Nov 2026)

Written by ER-270 (Opus 5.5, medium), work Sat 28 Nov 2026, 14:26 to about 15:00 Eastern (STEP 0 at 04:33). Question:
why every port run draws "garbled polygons" at the beach (ER-259 31.4; interpreter and generated VU1 alike) while
PCSX2 and the console draw it clean. LuciDin's description (asked first): the sky / distant scenery, spiky and
stretched, from card 2 walking out of the save room; shown the capture crop, he confirmed it is the dotted box over the
distant cliff. **Short answer: a GS backend bug. Both CPU rasterisers interpolate vertex colour and alpha with float
barycentric weights and truncate; a constant vertex alpha of 128 came out as 127 at about half of the pixels. The
distant scenery (a PSMT8 panorama) is cut out by an alpha test that passes when alpha < 0xFF; its background texels
have alpha 0xFF, so with 127 (MODULATE: 255 x 127 >> 7 = 253) the background passed in a dot pattern. Fixed by the
twenty-fourth local patch `patches/er270_gs_exact_constant.patch` (a value equal at all three vertices is used as it
is, as the GS does), default on, `PS2X_GS_EXACT_CONSTANT=0` = the original code. LuciDin, run 2: "the dotted box is
gone".** Change: `tools/recomp/ER-270_gs_exact_constant.md`.

### 33.1 How it was found (runs: LuciDin drove; card 2 = `p.ps2`, muted, secondary monitor, console hidden, pad on; run tables per handoff item 7)

| Run | Start | Build | What | Result |
|---|---|---|---|---|
| 1 | 14:26:46 | as shipped (ER-272's rebuild) | GS + VU1 capture, F9 x3 at the beach | 3 GS captures (`captures\gs\er270\gs_20261128_1427*` / `1428*`) and 3 VU1 captures (`captures\vu1\er270\`); all GS replays equal to live |
| 2 | 14:48 | with patch 24 (default on) | GS capture, F9 x3 at the same spot | 3 captures (`gs_20261128_1450*`); end VRAM equal to live in all 3; LuciDin: the dotted box is gone |

Steps (scratch tools in the session folder, not kept; outputs in `C:\rs\recomp\work_er270\`):

1. `er142_gs_replay --dump-frame` shows the frame *presented* during the capture, which is the previous frame (a
   capture with every textured vertex disabled gives the same image); the frame being drawn was read from
   `--dump-vram` (FRAME_1 FBP 0x46, FBW 10, PSMCT32, 640 x 224) with the CT32 swizzle.
2. The draws covering the dotted box were listed from the op stream: the far-cliff strip, TEX0_1 TBP0 8128, TBW 4,
   PSMT8, 256 x 128, CBP 15180 (CT32, CSM1, CLD 4), TEX1 MMAG / MMIN linear, TEST_1 0x70FF5 (ATE, ATST LESS, AREF 0xFF,
   AFAIL KEEP, ZTST GREATER), MODULATE, vertex RGBA (23, 26, 39, 128) at every vertex, PATH1 (VU1). Setting ADC on just
   that texture's 64 vertices removes the whole box (the sky shows instead).
3. Local memory was ruled out: the frame streams the sky (512 x 256 CT32 at 6720) through the blocks of the terrain's
   PSMT8 textures (6720-8768) and restores them with two CT32 uploads (record 2972 at the end of a frame, record 5 at
   the start of the next); a capture cut after record 11 and replayed shows the panorama clean in local memory when it
   is drawn (decoded with the backend's own P8 tables). The texture page cache held a HUD page at the capture start
   (not stale), and the original rasteriser (`PS2X_GS_RASTER=0`) gives the same VRAM.
4. The texture's CLUT: indices 0-2 alpha 0xFF (index 1 = the light green background, 2 = the dark green), the rest
   0x80. An emulation of the draw in Python (the backend's barycentrics, bilinear filter) gives a clean island
   silhouette with the background cut; the port's pixels that wrongly passed carry **alpha 253** in the frame buffer
   (233 of them in the strip's top rows, against 128 for the clear colour) = 255 x 127 >> 7: the vertex alpha was 127.
5. Cause in the code: `gs_cpu_backend.cpp` `DrawTriangle` and `er143_gs_raster.inl` compute
   `clampU8(static_cast<int>(v0.a * w0 + v1.a * w1 + v2.a * w2))` with `w2 = 1 - w0 - w1` in float; the same for R, G,
   B and fog, and Z in double from the float weights.

What the GS does (evidence, read from code, not assumed): PCSX2's software renderer (GitHub, master, read Sat 28 Nov
2026 after checking robots.txt: `GSVertexSW.h`, `GSRasterizer.cpp` `DrawTriangle`, `GSSetupPrimCodeGenerator.all.cpp`,
`GSDrawScanline.cpp` `CSetupPrim`) builds every gradient from vertex differences (`v1 - v0`, `v2 - v0`, `v2 - v1`), so
three equal colours give a gradient of exactly 0 and the vertex value at every pixel; there is no special case. Its
later fixed-point steps (scale constants and the final 8-bit conversion) were not read. Together with LuciDin's PCSX2
and console observation (clean), the 127 is a port bug.

### 33.2 Proofs (replays with the patched `er142_gs_replay`; check = `PS2X_GS_RASTER=check`, fast against original)

| Captures | Old path (`PS2X_GS_EXACT_CONSTANT=0`) | New (default), `PS2X_GS_RASTER` = 1 / 0 / check |
|---|---|---|
| ER-142's 5 (`gs\gs_20261123_*`), ER-141's 2 (`gs\er141\`), ER-270 run 1's 3 | end VRAM = live in 9 of 10; capture 2 (a menu) already differed before this card (the pre-ER-270 tool too) and equals live with `PS2X_SPRITE_FLIP=0` (ER-200's fix, expected) | VRAM changes in all 10 (expected: they draw Gouraud triangles with constant values); the three rasteriser modes give the same hash; check 0 mismatches; latches 0 mismatches |
| ER-200's 3 format-1 captures (`base_agetec`, `base_fmv`, `base_fromlogo`) | = live | unchanged (= live): logo and movie, no such triangles |
| ER-200's `fix_agetec`, `fix_fmv` | format 2: the tool refuses them (known, ER-255) | not replayed |

Presented-frame hashes do not change in any capture (each capture presents the frame drawn before it starts).
Where the new output differs from the old (frame buffer, 640 x 224):

| Capture | Pixels changed | Small changes (RGB delta 0-4, alpha +1 or +2) | Large changes |
|---|---|---|---|
| ER-270 run 1, capture 3 (the far cliff) | 93,953 | 90,184 | 3,769: RGB > 4 and alpha 253 -> 128, exactly the pixels that now fail the alpha test (the far-cliff background) |
| ER-270 run 1, capture 1 | 87,184 | 85,297 | 1,887, the same kind |
| ER-142 capture 4 (Waterfall Cavern) | 120,473 | all (RGB 0-3, alpha +1) | none |
| ER-142 capture 0 (in-game menu over 3D) | 123,783 | all | none |

The small changes are what 128 instead of 127 does to a MODULATE colour (texel x vertex >> 7) and to the written
alpha; every large change is an alpha-test pass that became a fail. No other kind of difference occurs.

Run 2's captures (made with the fix): end VRAM equal to live in all 3; capture `gs_20261128_145024_2` reports **1
latch mismatch**, the same with every switch (`PS2X_GS_PRESENT` 0 / check, `PS2X_GS_RASTER=0`,
`PS2X_GS_EXACT_CONSTANT=0`); the ER-145 presenter check reports 0. A latch reads the buffer drawn before the capture,
which this fix does not draw, so it is not from this change; its cause is not traced (follow-up).

### 33.3 Files

- Recomp: `patches/er270_gs_exact_constant.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 24,
  `tools/recomp/ER-270_gs_exact_constant.md`, this section.
- Outside git: `C:\rs\recomp\work_er270\` (a / b trees, apply test, `before\` = the as-shipped exe and replay tool,
  frame and texture decodes, the replay matrix), run script `C:\rs\recomp\scripts\er270_run.ps1`, logs
  `C:\rs\recomp\er270_*`, shots `C:\rs\recomp\shots\er270_r*`, captures `E:\Claude\Project Ringsmith\captures\gs\er270\`
  (6) and `...\vu1\er270\` (3).

### 33.4 Not verified / Unconfirmed / left open

- Values that differ between vertices are still interpolated in float and truncated; the GS's own fixed-point DDA may
  differ from that by one at some pixels (PCSX2's scale constants and final conversion not read). A faithful DDA is a
  possible follow-up; nothing visible is known from it.
- No PCSX2 GS dump of the same frame was made (no PCSX2 launch); the "clean on PCSX2 / console" side is LuciDin's
  observation.
- The VU1 captures of run 1 were not needed (the vertices were right) and were not analysed.
- Other scenes were not checked live with the fix (the replays cover cavern, menus, logo, movie, beach).
- The 1 latch mismatch in run 2's third capture (above). `ps2x_tests` not run.
- "Panorama", "island", "background" are **Unofficial** descriptions of what the texture shows.

## 34. ER-260: VU1 fast flag paths and SIMD lanes, proven equal (the VU1 design's phase 2, "ER-139d") (Sat 28 Nov 2026)

Written by ER-260 (Opus 5.5, high), Sat 28 Nov 2026, 15:08 to 19:25 Eastern (LuciDin away between runs, about 15:40-17:40 and 17:50-19:05).
Question (ER-272's rank 1): make the translated VU1 code's exact arithmetic and flags faster, every guest-visible bit
the same, proven. **Short answer: the twenty-fifth local patch `er260_vu1_fast.patch` adds `src/lib/vu/ps2_vu1_fast.h`
(SSE2 versions of the FMAC value / exact value / flags, MAX / MINI and FTOI that run the very same IEEE operations four
or two lanes at a time, with the branches turned into exact masks); the generator now emits each program as
`runT<kFast>`, `runT<false>` being ER-259's code op for op. 0 differences everywhere (exhaustive domains of 2^32 cases
per op, 132 million random cases, 10 captures, about 92,000 forced bail-outs, a live check of 3.1 million runs), host
MXCSR exception bits included. The translated VU1 code is 2.8-3.0x faster in the replays and 2.7-2.8x live: the
corridor goes from 30 to 40 FPS (game thread 25.8 -> 16.4 ms), the beach from 20 to 30 FPS (37.0 -> 17.3 ms). Default
on by LuciDin's yes (Sat 28 Nov 2026, about 19:19 Eastern): `PS2X_VU1_FAST` unset or `1` = the fast paths, `0` = the
original path.**

### 34.1 What was built

- **`src/lib/vu/ps2_vu1_fast.h`** (`vu1f`, Unofficial): `fmac<Form, Src, Dest, Bc>` for the forms ADD / SUB / MUL /
  MADD / MSUB and the sources bc / Q / I / vector (the crossed OPMSUB / OPMULA keep the phase-1 helper; neither
  program uses them), `maxMini<Max, Src, Dest, Bc>`, `ftoi<Shift, Dest>`, `normalize4`. One call replaces
  `vu1x::fmac` + `fmacMacStatus` + the lane copies: the value goes into the dest lanes of the destination copy, MAC,
  status bits and the product-sum sticky bits into the same locals. SSE2 only (the x64 baseline; the runtime's flags).
- **Why it is the same (the proof in words; the file's head comment):** every value comes from the same IEEE-754
  operation on the same operands (ADDPS / MULPS for ADDSS / MULSS, ADDPD / MULPD for ADDSD / MULSD, CVTPS2PD,
  CVTTPD2DQ for CVTTSD2SI), and a packed SSE operation gives per lane the scalar result under the same MXCSR; no
  fusing, no reassociation. normalizeOperand's exponent tests become integer compares; fmacExactFlags' signbit / fabs
  / zero / over / under tests become the sign bit and ordered double compares (the exact value is always finite:
  normalised operands); MAX / MINI's `(a > b) ? a : b` and `(a < b) ? a : b` are MAXPS / MINPS by definition (Intel
  SDM, signed zeros included); floatToInt's saturation is `truncate(min(x, INT_MAX))` (CVTTPD2DQ gives INT_MIN for every
  lane at or below INT_MIN). Lanes outside dest are set to +0 first, so they raise no host exception flag; results go
  only into dest lanes.
- **The generator** (`tools/recomp/vu1recomp`): `template <bool kFast> runT`, and `run` calls `runT<true>` or
  `runT<false>` by `vu1rc::fastPaths()` (one load per run). Each FMAC / MAX / MINI / FTOI site is
  `if constexpr (kFast) { fast call } else { ER-259's text }`: 208 sites in 0x1000, 185 in 0x2000. Removing those two
  lines per site gives ER-259's generated files byte for byte (checked with `diff`), so `runT<false>` is the original
  path. The report line counts the sites.
- **The switch** `PS2X_VU1_FAST` (patch 25, `ps2_vu1_recomp.h` / `.cpp`): read once at start; unset or `1` = on (after
  LuciDin's yes; it was unset = off until then), `0` = the original path, anything else = the original path with one
  log line; `vu1rc::setFastPaths` for tools; the `[er258]` summary line and the replay tool print it.
- **Tests** `ps2xTest/src/ps2_vu1_fast_tests.cpp` (in `er139_vu1_tests` and `ps2x_tests`): R (random) always,
  X (exhaustive) with `ER260_EXHAUSTIVE=1` (`ER260_THREADS`, default 16; about 3 minutes); `ER260_TEST_SCALE`.

### 34.2 Proofs

| Proof | Result |
|---|---|
| R: random cases, every form x source x bc x dest (FMAC 525 instantiations, MAX / MINI 180, FTOI 60); edge values, cancelling operands, accumulators equal or opposite to the product and their neighbours; MXCSR round toward zero, RZ + FTZ, RZ + DAZ, round to nearest; compared: all 4 lanes, MAC, status, sticky and the MXCSR exception bits each side raised (`ER260_TEST_SCALE=4`) | FMAC 88,000,000, MAX / MINI 22,000,000, FTOI 22,000,000: **0 differences** |
| X: normalisation, all 2^32 bit patterns; FTOI0 / 4 / 12 / 15, all 2^32 lane patterns each; ADD / SUB / MUL / MAX / MINI (vector, xyzw), every pair of a 2^16-value domain (every sign and exponent, 7 high mantissa bits, half with random low bits): 2^32 each; MADD / MSUB, every pair of a 2^14-value domain x 16 accumulators: 2^32 each | 12 x 2^32 (51.5 billion) lane cases: **0 differences**, MXCSR bits included |
| Found and fixed on the way | FTOI: the first version clamped before converting and raised no IE where the phase-1 code does. MSVC compiles `floatToInt`'s INT_MAX test as a branch and folds the INT_MIN test into CVTTSD2SI, so IE is raised for a lane below INT_MIN. Values were equal in all 2^32 x 4 cases; the fast path now clamps only at INT_MAX and raises the same bits |
| ER-257's 4 + ER-259's 6 captures (save room, corridor x2, NEWGAME cutscene, combat x3, beach camera turn / pause menu x3; 124,310 runs) through `er139_vu1_replay`, `PS2X_VU1_FAST=1` | **0 differences** with `PS2X_VU1_RECOMP=1` (every run translated and ended in it); check: **124,310 compared, 0 mismatches, 0 bookkeeping-only**; the timing passes with `FAST` 0 and 1 (5 passes each) also 0 differences |
| Forced bail-outs (`--debug-bail` build, `PS2X_VU1_FAST=1`, seeds 11 / 22 / 33 / 44 in mode 1 and 55 in check mode, 5 captures each) | **92,045 bail-outs at random pair boundaries, 0 differences**; check: 35,873 compared, 0 mismatches |
| Live check (run C below) | **3,145,728 runs compared, 0 mismatches, 0 bookkeeping-only**, every run translated |
| Upstream and ER-258 tests in `er139_vu1_tests` | 56 of 57 pass; "MSCAL can start a VU1 XGKICK program and update GS VRAM" fails as before ER-258 (pre-existing, spike 30.2) |

### 34.3 Speed

Replay median pass, ms (`er139_vu1_replay`, quiet machine, as-shipped build, `PS2X_VU1_RECOMP=1`; original path = mean
of two 5-pass medians with `PS2X_VU1_FAST=0`, fast = the same with `1`; interpreter = `PS2X_VU1_RECOMP=0`, 3 passes):

| Capture | Runs | Interpreter | Generated, original path | Generated, fast paths | Fast vs original | Fast vs interpreter |
|---|---|---|---|---|---|---|
| Save room | 3,200 | 136.2 | 37.6 | 13.5 | 2.80x | 10.1x |
| Corridor (capture 2) | 7,440 | 321.0 | 90.6 | 31.8 | 2.84x | 10.1x |
| Corridor (capture 3) | 7,440 | 324.8 | 90.8 | 31.7 | 2.87x | 10.2x |
| NEWGAME cutscene | 11,105 | 535.4 | 158.6 | 52.9 | 3.00x | 10.1x |
| Combat (3 captures) | 6,688 / 15,570 / 15,807 | 327.1 / 730.8 / 722.8 | 89.5 / 207.0 / 207.5 | 31.2 / 71.0 / 71.5 | 2.87-2.91x | 10.1-10.5x |
| Beach, camera turn / pause menu (3) | 19,020 each | 987.0 / 991.6 / 981.0 | 287.6 / 287.6 / 287.3 | 96.1 / 97.1 / 97.8 | 2.94-2.99x | 10.0-10.3x |

The design (section 7) estimated phase 2 at 8-9.5x the interpreter; ER-272 estimated 1.5-2x on the translated code.
Measured: 2.8-3.0x on the translated code, about 10x the interpreter. The helpers were a larger share than the
profile's split suggested (the phase-1 FMAC also called the C runtime's `dsign` / `fabs` per lane).

Live (Sat 28 Nov 2026; ER-272's temporary counters, `work_er260\scripts\er260_diag.py` (a copy of ER-272's), removed
afterwards; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each;
LuciDin drove; run tables per handoff item 7):

| Run | Start | Switch | Route | Result |
|---|---|---|---|---|
| 1, 2, 2b | 15:38, 17:44, 17:47 | 0 / 1 / 1 | CONTINUE, save room, corridor, beach | **not valid**: the exe held the `--debug-bail` generated set (my error: the release files were copied back with their old timestamps, so the build kept the debug objects; replays and proofs used the right exes). Run 2 also stopped at the Agetec logo about 5 s after launch, game thread busy, before any VU1 run (VU1 runs 0 for the whole run; LuciDin: never seen there); not chased (34.5) |
| A | 19:05 | `PS2X_VU1_FAST=0` | the same, about 30 s standing in each | baseline below |
| B | 19:09 | `PS2X_VU1_FAST=1` | the same | below |
| C | 19:14 | `PS2X_VU1_RECOMP=check`, `FAST=1` | the same | 3,145,728 runs compared, 0 mismatches |

Per frame (means over the standing windows; game-thread busy includes the StoreImage drain; VU1 = the translated
part, XGKICK / GIF / ring write included, as ER-272's counter):

| Spot | FPS A -> B | Game thread busy, ms | VU1 translated, ms | us per VU1 run | GS thread busy, ms (B) |
|---|---|---|---|---|---|
| Save room | 59.7 -> 59.9 | 12.5 -> **7.3** | 7.8 -> 2.9 | 12.1 -> 4.5 | 12.1 |
| Cave corridor | 29.9 -> **39.9** | 25.8 -> **16.4** | 19.4 -> 7.1 | 13.1 -> 4.8 | 19.2 |
| Beach, first view | 20.0 -> **30.7** | 37.0 -> **17.3** | 30.7 -> 11.1 | 16.1 -> 5.8 | 22.4 |

Reading it: the corridor's game thread is now under the 16.7 ms budget; about 5 ms of its 16.4 is the StoreImage
drain, waiting for the GS thread (19.2 ms), which is now the corridor's bound. 40 FPS is the count of DISPFB1 changes
per second, a mix of one- and two-VBlank frames (a reading, **Unconfirmed**). The beach's game thread (17.3 ms) and
GS thread (22.4 ms) both fit the 33.3 ms step, so it runs at 30. Next for 60 everywhere: the GS side (ER-252 / ER-144).

### 34.4 Files

- Recomp: `tools/recomp/vu1recomp/gen.py`, `__main__.py`; `patches/er260_vu1_fast.patch` (+ `C:\rs\recomp\patches\`),
  `patches/README.md` row 25; `tools/recomp/ER-139_vu1_recomp.md` (the fast paths); `docs/vu1_recomp_design.md`
  (ER-139d row, Q10); this section.
- Patch 25's files: `ps2xRuntime/src/lib/vu/ps2_vu1_fast.h` (new), `include/runtime/ps2_vu1_recomp.h`,
  `src/lib/vu/ps2_vu1_recomp.cpp`, `tools/er139_vu1_replay.cpp`, `tools/er139_vu1_tests_main.cpp`, `CMakeLists.txt`,
  `ps2xTest/src/ps2_vu1_fast_tests.cpp` (new), `ps2xTest/CMakeLists.txt`, `ps2xTest/src/main.cpp`.
- Outside git: generated code `game_build\ps2xRuntime\src\runner_vu1\` (regenerated by `build_game.bat`); scratch
  `C:\rs\recomp\work_er260\` (pre copies, generated sets, scripts, logs, bin, shots).

### 34.5 Not verified / Unconfirmed / Unofficial

- The LTCG / AVX2 builds were not built with the fast paths (the MXCSR-bit equality depends on how the compiler
  compiles the phase-1 code: rerun `er139_vu1_tests` with `ER260_EXHAUSTIVE=1` in those trees before LTCG goes on,
  ER-254); `ps2x_tests` was not built; ER-145's GS replay matrix was not run (no GS file changed).
- Live runs covered the save room, corridor and beach only (the replays cover the cutscene, combat, camera turn, pause
  menu); other areas, the world map and menus were not run with the fast paths.
- The Agetec-logo stop in run 2 (before any VU1 run, so not from this patch) was not investigated.
- The 40 FPS reading (above). Names `vu1f`, `runT`, `kFast`, "fast-path site" are **Unofficial**.

## 35. ER-276: the exact GS kernel on the CPU, proven equal to Software (ER-144's build card a) (Sat 28 - Sun 29 Nov 2026)

Written by ER-276 (Opus 5.5, high), Sat 28 Nov 2026 19:27 - 20:35 and Sun 29 Nov 2026 from 17:23 Eastern (the session
sat idle in between). Question (design `docs/gs_compute_design.md` 6.1 steps 1-2 and open question Q2): the
groundwork of the exact compute-shader GS renderer on the CPU, before any GPU code: what MSVC really compiles in
Software's draw paths, a soft-float library equal to the host SSE in every MXCSR mode, the shared kernel and a
diagnostic backend equal to Software over every capture and a fuzzer, the real stale page-cache reads and pass breaks,
and captures of the scenes the census lacked. **Short answer: all done, 0 differences anywhere.** The twenty-sixth
local patch `er276_gs_kernel.patch` (diagnostic, off by default, `PS2X_GS_KERNEL=1` / `count`) adds
`src/lib/gs/gpu/gs_softfloat.h`, `gs_exact_kernel.h` and the diagnostic backend; Software is unchanged and stays the
default. Soft float: 355,187,236,352 cases against the CPU, 0 differences. Kernel: the replay matrix over all 29
readable captures (754 replays) gives Software's end VRAM and presented frames in every setting, ER-141's check mode
0 mismatches; the fuzzer 0 differences in 9,575,025 random primitives, 851,314 CLUT loads and 213,661 TEXFLUSHes. **Q2 answered: real stale reads exist, 64 of them, in one sprite of the new
title-screen capture, and all 64 are the reads before that sprite's first miss (the design's "stale lead"); 0 in the
other 28 captures, 0 stale CLUT reads, 0 ordered-path triggers.** Change: `tools/recomp/ER-276_gs_kernel.md`.

### 35.1 What MSVC compiles (the disassembly inventory)

A fan-out helper disassembled the as-shipped `gs_cpu_backend.cpp.obj` (MSVC 14.41, `/O2 /Ob2`, `/fp:precise`, SSE2)
and `er142_gs_replay.exe`; the whole inventory is `tools/recomp/ER-276_float_inventory.md` (raw listings in
`C:\rs\recomp\work_er276\inv\`). It settles design 4.4's Unconfirmed rows and Q3:

| Question | Answer (from the instructions) |
|---|---|
| FMA, x87, `rcpss`, `roundss` in the object | none |
| `(int)float`, `(uint16_t)float` | `cvttss2si r32` (307 + 50 sites); the uint16 cast keeps the low 16 bits, so NaN or >= 2^31 gives 0 |
| `(u32)double` (z) | one `cvttsd2si r64`, low 32 bits: negative values wrap (-1.0 gives 0xFFFFFFFF), NaN / beyond +-2^63 give 0 |
| Divisions | every source division is a real `divss`, except `/ 16.0f`, which becomes `* 0.0625f` (exact) |
| Order of sums | z, colours and fog as `(v1 x w1 + v0 x w0) + v2 x w2`; u, v, s, t, q in source order; `w2 = (1 - w0) - w1`. Operands are swapped in places (bit-exact except NaN payloads), never regrouped |
| `std::min({...})` / `std::max({...})` | calls to the STL's `__std_min_f` / `__std_max_f`: scalar `minss elem, cur` / `maxss elem, cur` chains (a NaN in the first element propagates, in the others is ignored) |
| `std::floor` / `std::ceil` | calls to the CRT's `floorf` / `ceilf`; ucrtbase 10.0.26100.7623 runs `roundss` (imm 9 / 0xA) on this CPU |
| Compares | `comiss` everywhere (NaN never takes the "less" branch: a NaN weight is not skipped); `spriteW < 1.0f` is `maxss 1.0, w` |
| ER-272's `expf` | none is called: the exe imports only `floorf`, `ceilf`, `lroundf`; their SSE4.1 bodies in ucrtbase follow the export `expf` with no export between, so a profiler naming code by the nearest export says `expf` (reading, Unconfirmed: ER-272's profile itself not reread). It is the per-pixel `floorf` of the bilinear sample |
| One constant fold | Er143DrawSprite's STQ sample folds `1 / fabsQ(1.0f)` and multiplies `texW x s`; the original DrawSprite computes `(1.0f x s) x texW` at run time. Equal except under FTZ with a denormal s (never in the game: FTZ = 0 in every capture); the kernel follows whichever path Software takes for that primitive |

### 35.2 Soft float (`gs_softfloat.h`) against the CPU

`tools/recomp/er276_softfloat_tests.cpp`: each soft-float operation against the host's own SSE instruction through
intrinsics (and the CRT's floorf / ceilf), in all 16 MXCSR modes (RC x FTZ x DAZ, exception masks set):

| Test | Cases per mode | Result |
|---|---|---|
| add32, sub32, mul32, div32, minss, maxss, comigt, comige: all pairs of a 4,096-value edge domain (every sign, 32 exponents incl. 0 / 1 / 254 / 255, 64 mantissas incl. 0 / 1 / all-ones / halfway patterns: denormals, Inf, quiet and signalling NaNs) + 50 M random pairs (uniform bits; close exponents; the denormal area; short mantissas; near-cancellation; tiny x huge) | 66.8 M each | 0 differences |
| add64, sub64, mul64, ucomisd equality: all pairs of a 3,168-value edge domain + 30 M random pairs (incl. doubles made from floats, as `z x (double)w`) | 40.0 M each | 0 differences |
| cvttss2si, cvtsi2ss, cvtss2sd, floorf, ceilf: **every binary32 bit pattern / every int32** | 2^32 each | 0 differences |
| cvttsd2si r64: edge domain + 30 M random (incl. `z + 0.5` shapes) | 30 M | 0 differences |
| **Total** | **355,187,236,352** | **0 differences** |

Rules confirmed by these tests: DAZ applies to every operand (compares and min / max included, which return the
zeroed operand); FTZ flushes every result that is tiny after rounding, exact ones included; NaN: the first operand's
NaN quieted, else the second's; invalid operations give 0xFFC00000.

### 35.3 The shared kernel and the diagnostic backend

`gs_exact_kernel.h` writes Software's draw paths once in a C++ / GLSL common subset (integer types and functional
casts, no pointers, references only as `inout`, memory through hooks), every float and double operation through soft
float in the compiled order of 35.1: triangles / strips / fans with ER-270's exact constants (both settings), sprites
with ER-200's flip (both settings), lines, points, every frame / Z / texture psm (the original paths' generic ones
too), CLUT lookup and loads with the CLD decision, nearest and bilinear sampling (ER-104's rounding), every wrap
mode, texture functions, fog, tests, blending, FBA, FBMSK, 16-bit packing, addressing with the RMW rules. The
diagnostic backend (`gpu/er276_kernel_backend.inl`) runs it inside `GSCpuBackend` on that backend's own memory, CLUT
and texture page cache, so every existing proof tool compares it with Software unchanged. `PS2X_GS_KERNEL=1
PS2X_GS_THREAD=check` makes ER-141's check mode compare the kernel against a Software shadow at every presented frame
and readback (the frontend now sets the shadow to Software explicitly).

**Replay matrix** (`er142_gs_replay`, `C:\rs\recomp\work_er276\scripts\matrix.sh`): 29 readable captures (ER-142's
5, ER-141's 2, ER-200's 3 format-1, ER-270's 6, ER-276's 13; ER-200's two format-2 ones stay unreadable, ER-255), each
with Software and with the kernel, `PS2X_GS_THREAD` 0 / 1 / check x `PS2X_SPRITE_FLIP` 1 / 0 x
`PS2X_GS_EXACT_CONSTANT` 1 / 0, plus `PS2X_GS_RASTER=0` (the original rasteriser): 754 replays.

| Result | Count |
|---|---|
| Software / kernel pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Check-mode replays (kernel against the Software shadow) with a mismatch | **0 of 232** (every presented frame, VRAM + state compare and returned value) |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Latch mismatches against the live run | the same on both sides: ER-274's known latch in `gs_20261128_145024_2` (every setting), and new capture `gs_20261129_173512_0` with patch 24 switched off (it was captured with patch 24 on) |

Final binary (after the GLSL-keyword renames and the stale-read detail): the 29 captures with the kernel, GS thread 1 and check: 58 of 58 equal to Software, check mode 0 mismatches. **Software unchanged**: the replay tool built before ER-276 (`work_er276\inv\er142_gs_replay.exe`) and the patched build with `PS2X_GS_KERNEL` unset give the same end VRAM and presented frames on all 29 captures.

**Fuzzer** (`er276_gs_fuzz`, `scripts/fuzz_campaign.sh`): Software and the kernel on two copies of the same random
4 MiB, the same random primitives (all types; frame CT32 / CT24 / CT16 / CT16S and the original path's Z32 / Z16 /
T8 / T4HL / invalid; Z formats incl. an invalid one; every texture psm incl. Z and invalid; random TEST / ALPHA /
FBA / PABE / FBMSK / fog / TEXA / CLAMP incl. region modes; random q / s / t incl. any bit pattern, z incl. negative,
huge and NaN; equal colours and z for ER-270's path), CLUT loads with every CLD and TEXFLUSHes, each primitive under
a random MXCSR (half the game's five values, half any of the 16 modes); local memory and the state blob compared
after every call.

| Campaign | Runs | Steps each | Primitives | CLUT loads | TEXFLUSH | Differences |
|---|---|---|---|---|---|---|
| `PS2X_GS_EXACT_CONSTANT` 1 / 0 x `PS2X_SPRITE_FLIP` 1 / 0 x ER-143 on / off, seeds 11 / 12, all MXCSR modes | 16 | 500,000 | 7,199,408 | 640,264 | 160,328 | 0 |
| large primitives (`--big`: scissor up to 400 x 300), seeds 21-24 | 4 | 40,000 | 143,817 | 12,872 | 3,311 | 0 |
| the game's MXCSR values only (`--mx game`), seeds 31 / 32 | 2 | 300,000 | 540,071 | 48,028 | 11,901 | 0 |
| **first campaign total** | **22** | | **7,883,296** | **701,164** | **175,540** | **0** |
| final binary (after the renames): the same combinations with seed 41 x 200,000, `--big` 51 / 52, `--mx game` 61 | 11 | | 1,691,729 | 150,150 | 38,121 | 0 |


Negative control: a one-operation change planted in the kernel (`>=` to `>` in the bilinear rounding) was caught by
the fuzzer at step 26 (25 bytes, 0x98 against 0x96); reverted.

Cost on the CPU (single thread, replay draw time without latches, noisy: fuzzers ran alongside): corridor 20 -> 405
ms, beach 29 -> 694 ms, NEWGAME cutscene 37 -> 718 ms, FromSoftware logo 219 -> 1,200 ms: the integer soft-float path
is 5-24x Software's float code per pixel on one core (input to ER-144c's GPU estimate; design 4.2 assumed 4-5
thousand integer instructions per pixel).

### 35.4 Stale page-cache reads, passes and the ordered path (Q2, exact counts)

`PS2X_GS_KERNEL=count`, GS thread off, default settings, one replay per capture (`scripts/count_all.sh`,
`C:\rs\recomp\work_er276\counts.txt`). Pages are the exact 8 KiB pages every texel / CLUT / frame / Z access touches
(not the census's estimates); transfers use the pages of their TRXREG rectangle; a pass follows design 5.1's rules.

| Capture | Scene | Primitives (touching memory) | Texel reads | Stale reads | CLUT loads / stale entry reads | Ordered-path triggers | Passes SF / HF | Breaks: target / transfer / sync (SF) |
|---|---|---|---|---|---|---|---|---|
| `gs_20261124_162033_0` | ER-141 0, corridor | 9,675 (2,161) | 1,157,869 | 0 | 157 / 0 | 0 | 8 / 8 | 2 / 0 / 6 |
| `gs_20261124_162129_1` | ER-141 1, beach | 23,130 (7,221) | 1,619,445 | 0 | 64 / 0 | 0 | 8 / 11 | 1 / 2 / 5 |
| `base_agetec` | ER-200 Agetec movie | 40 (40) | 22,937,600 | 0 | 0 / 0 | 0 | 34 / 34 | 0 / 0 / 34 |
| `base_fmv` | ER-200 FMV | 40 (40) | 22,937,600 | 0 | 0 / 0 | 0 | 40 / 40 | 0 / 0 / 40 |
| `base_fromlogo` | ER-200 FromSoftware logo | 400 (360) | 5,734,400 | 0 | 0 / 0 | 0 | 317 / 317 | 0 / 265 / 52 |
| `gs_20261128_142734_0` | ER-270 1, beach | 14,639 (6,592) | 1,947,677 | 0 | 64 / 0 | 0 | 8 / 11 | 1 / 2 / 5 |
| `gs_20261128_142743_1` | ER-270 1, beach | 22,254 (5,687) | 1,919,245 | 0 | 64 / 0 | 0 | 7 / 10 | 1 / 1 / 5 |
| `gs_20261128_142806_2` | ER-270 1, beach (far cliff) | 6,873 (2,697) | 2,255,577 | 0 | 47 / 0 | 0 | 6 / 8 | 0 / 1 / 5 |
| `gs_20261128_145011_0` | ER-270 2, beach | 11,187 (5,738) | 2,299,257 | 0 | 47 / 0 | 0 | 5 / 7 | 1 / 2 / 2 |
| `gs_20261128_145019_1` | ER-270 2, beach | 16,874 (5,705) | 1,929,481 | 0 | 64 / 0 | 0 | 7 / 10 | 1 / 1 / 5 |
| `gs_20261128_145024_2` | ER-270 2, beach | 14,548 (26) | 595,761 | 0 | 64 / 0 | 0 | 4 / 4 | 1 / 0 / 3 |
| `gs_20261128_203143_0` | ER-276, title | 12 (11) | 176,128 | 64 | 4 / 0 | 0 | 11 / 11 | 2 / 8 / 1 |
| `gs_20261128_203155_1` | ER-276, story text | 1 (1) | 573,440 | 0 | 0 / 0 | 0 | 1 / 1 | 0 / 0 / 1 |
| `gs_20261128_203231_2` | ER-276, story picture to cutscene | 31,126 (18,107) | 2,237,832 | 0 | 97 / 0 | 0 | 7 / 9 | 3 / 1 / 3 |
| `gs_20261128_203243_3` | ER-276, cutscene (ship) | 33,297 (19,036) | 2,229,872 | 0 | 97 / 0 | 0 | 7 / 9 | 3 / 1 / 3 |
| `gs_20261129_173200_0` | ER-276, story picture (boat) | 1 (1) | 573,440 | 0 | 0 / 0 | 0 | 1 / 1 | 0 / 0 / 1 |
| `gs_20261129_173315_1` | ER-276, cutscene (Cain in the boat) | 25,544 (10,650) | 4,398,028 | 0 | 89 / 0 | 0 | 5 / 8 | 0 / 2 / 3 |
| `gs_20261129_173512_0` | ER-276, cutscene start | 30,348 (18,117) | 2,237,904 | 0 | 97 / 0 | 0 | 6 / 9 | 0 / 2 / 4 |
| `gs_20261129_173522_1` | ER-276, cutscene (ship) | 33,305 (19,187) | 2,230,168 | 0 | 97 / 0 | 0 | 6 / 8 | 0 / 1 / 5 |
| `gs_20261129_173536_2` | ER-276, cutscene (boat) | 23,219 (4,246) | 4,167,069 | 0 | 73 / 0 | 0 | 5 / 6 | 0 / 1 / 4 |
| `gs_20261129_173731_0` | ER-276, memory-card load | 58 (58) | 645,632 | 0 | 112 / 0 | 0 | 41 / 41 | 0 / 40 / 1 |
| `gs_20261129_173742_1` | ER-276, save room | 1,648 (482) | 867,401 | 0 | 58 / 0 | 0 | 3 / 4 | 1 / 0 / 2 |
| `gs_20261129_173806_2` | ER-276, beach | 15,357 (6,891) | 1,904,185 | 0 | 64 / 0 | 0 | 5 / 8 | 1 / 2 / 2 |
| `gs_20261129_173814_3` | ER-276, pause Options | 199 (199) | 802,512 | 0 | 394 / 0 | 0 | 163 / 163 | 0 / 162 / 1 |
| `gs_20261123_171518_0` | ER-142 0, in-game menu | 1,728 (608) | 986,331 | 0 | 58 / 0 | 0 | 6 / 7 | 1 / 0 / 5 |
| `gs_20261123_171536_1` | ER-142 1, in-game menu | 4,220 (2,118) | 1,379,667 | 0 | 59 / 0 | 0 | 9 / 9 | 3 / 0 / 6 |
| `gs_20261123_171551_2` | ER-142 2, menu | 238 (238) | 825,496 | 0 | 464 / 0 | 0 | 124 / 124 | 0 / 121 / 3 |
| `gs_20261123_171601_3` | ER-142 3, in-game menu | 3,462 (1,842) | 1,260,403 | 0 | 59 / 0 | 0 | 4 / 4 | 0 / 0 / 4 |
| `gs_20261123_171619_4` | ER-142 4, corridor | 10,119 (2,294) | 1,218,355 | 0 | 179 / 0 | 0 | 19 / 19 | 0 / 10 / 9 |
| **All 29** | | 333,542 | 94,047,775 | **64** | 2,572 / **0** | **0** | | RAW 0, WAR 0, CLUT 0 everywhere |

- **Stale reads: 64, all in the title screen** (`er276/gs_20261128_203143_0`, draw 3: a CT32 sprite at TBP 6720,
  TBW 16, nearest): the cache holds page 210 when it starts, its first miss is read 64, and the stale reads are
  reads 0-63, the 64 texels of its first row on page 210. **No stale read follows a first miss in any capture**, which
  is exactly design 4.5's model; 0 stale CLUT entry reads in 2,572 CLUT loads. So the stale lead is needed (the title
  pays for it), not only a safeguard.
- **Ordered-path triggers: 0** (no feedback, frame / Z alias, x >= FBW x 64, 4 MiB wrap, line, point or odd format).
- **Passes** match the census where it had the scene (menu 2: 124; corridor 19 against the census's 20; beach 4-8) and are
  lower in the logo (317 vs 357; the census's page sets were conservative). Under HF rules the rounding-mode changes
  add 0-3 passes per gameplay frame. Breaks are by target change, transfers and syncs only: **RAW, WAR and CLUT
  breaks are 0 everywhere.**

### 35.5 New captures (LuciDin drove; run tables per handoff item 7)

Runs Sat 28 Nov 2026 20:27 (1, invalid: the table never reached LuciDin, my error) and 20:30 (1b); Sun 29 Nov 2026
17:23 (1c), 17:30 (1d), 17:34 (1e), 17:36 (2); console hidden, muted, window on the secondary monitor, pad on,
card 2 = `p.ps2`, `C:\rs\recomp\scripts\er276_run.ps1`. Captures in `E:\Claude\Project Ringsmith\captures\gs\er276\`:

| Capture | Scene (from the screenshots) | Ops | Prims |
|---|---|---|---|
| `gs_20261128_203143_0` | title screen (NEWGAME / CONTINUE) | 29 | 12 sprites |
| `gs_20261128_203155_1` | opening story, text page | 3 | 1 |
| `gs_20261128_203231_2` | opening story, picture (knights) fading to the cutscene | 4,675 | 31,126 |
| `gs_20261128_203243_3` | NEWGAME in-game cutscene, first second (ship at sea) | 4,754 | 33,297 |
| `gs_20261129_173200_0` | opening story, picture (the boat leaving port) | 3 | 1 |
| `gs_20261129_173315_1` | in-game cutscene, Cain in the boat (about 1 min in) | 3,449 | 25,544 |
| `gs_20261129_173512_0` | in-game cutscene start (fade-in) | 4,648 | 30,348 |
| `gs_20261129_173522_1` | in-game cutscene, ship at sea | 4,758 | 33,305 |
| `gs_20261129_173536_2` | in-game cutscene, Cain in the boat | 3,386 | 23,219 |
| `gs_20261129_173731_0` | memory-card load screen (slot list) | 168 | 58 |
| `gs_20261129_173742_1` | save room, standing | 1,322 | 1,648 |
| `gs_20261129_173806_2` | beach, looking along the cliffs | 3,886 | 15,357 |
| `gs_20261129_173814_3` | pause menu, Options | 629 | 199 |

All 13 replay to their live end VRAM and presented frames with the default settings. Not captured: the cutscene's
later minutes (ER-272's "heavier" and "later" parts: the runs reached its first minute; whether the ship / boat
shots are the heavier part is Unconfirmed). Run 1c stopped at the Agetec logo on the attract loop's second pass
(ER-288's shape; told the dispatcher, not chased).

### 35.6 Files

- Recomp: `patches/er276_gs_kernel.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 26,
  `tools/recomp/ER-276_gs_kernel.md`, `tools/recomp/ER-276_float_inventory.md`, `tools/recomp/er276_softfloat_tests.cpp`,
  `tools/recomp/build_er276_tests.bat`, `tools/recomp/build_er276_fuzz.bat`, this section.
- Patch 26's files: `ps2xRuntime/src/lib/gs/gpu/gs_softfloat.h`, `gs_exact_kernel.h`, `er276_kernel_backend.inl` (new),
  `include/runtime/gs/gs_cpu_backend.h`, `src/lib/gs/gs_cpu_backend.cpp`, `src/lib/gs/er145_gs_present.inl`,
  `src/lib/gs/gs_frontend.cpp`, `tools/er142_gs_replay.cpp`, `tools/er276_gs_fuzz.cpp` (new), `CMakeLists.txt`.
- Outside git: `C:\rs\recomp\work_er276\` (`pre\`, `a\` / `b\`, `inv\`, `bin\`, `scripts\`, matrix / fuzz / count
  logs, run sheets), run script `C:\rs\recomp\scripts\er276_run.ps1`, logs `C:\rs\recomp\er276_*`, shots
  `C:\rs\recomp\shots\er276_*`, captures `E:\Claude\Project Ringsmith\captures\gs\er276\` (13).

### 35.7 Not verified / Unconfirmed / Unofficial

- The GLSL side of the common subset was not compiled (no glslang on this machine; ER-144b fetches it). The headers
  follow the subset's rules (GLSL keywords and built-in names avoided), but GLSL compilation is Unconfirmed.
- NaN payloads: the kernel follows the compiled operand order where the inventory gives it; the fuzzer feeds NaN
  operands, but two-NaN cases in commuted operations are rare in its stream.
- Transfers' page sets are the TRXREG rectangle's pages (an upload that wraps past its rectangle would touch others:
  not modelled). Clears count as primitives of their frame target.
- The cutscene's later minutes are not captured (35.5); the beach view's identity with ER-272's later view is
  Unconfirmed.
- The ucrtbase non-SSE4.1 floorf / ceilf path was not tested (this CPU has SSE4.1).
- Unofficial labels: SF, HF, shared kernel, stale lead, pass, ordered path (the design's); `Er276Mode`, `gsk_*`,
  `sf32_*`, "Count mode".

## 36. ER-277: the Hardware renderer's Vulkan host and non-draw commands, equal to Software (ER-144's build card b) (Sun 29 Nov 2026)

Written by ER-277 (Opus 5.5, high), Sun 29 Nov 2026 from 19:15 Eastern (paused 21:00 - 22:50 on LuciDin's word). Question
(design `docs/gs_compute_design.md` 2, 3, 5.4, 6.1 step 8, open question Q10): the GPU side of the exact compute-shader
GS renderer up to its draws: does the shared kernel compile as GLSL, can a headless Vulkan device on this machine do
every non-draw command exactly as Software, and does the whole Hardware mode give Software's results? **Short answer:
yes, 0 differences anywhere.** The twenty-seventh local patch `er277_gs_vulkan.patch` (EX option, off by default,
`PS2X_GS_RENDERER=hardware`) adds the Vulkan host, seven compute shaders and `GSGpuBackend`: local memory, the texture
page cache record and the CLUT versions live on the GPU and every upload, local-to-local and local-to-host transfer,
clear, CLUT load, snapshot and presenter page copy runs there; draws go through the ordered path, which in this card is
ER-276's shared kernel on the CPU (ER-278 moves them to the GPU). Software is unchanged and stays the default. Change:
`tools/recomp/ER-277_gs_vulkan.md`.

### 36.1 The shared kernel as GLSL (the first step)

glslang `vulkan-sdk-1.4.341.0` (16.2.0, fetched through FetchContent) compiles `gpu/gs_softfloat.h` and
`gpu/gs_exact_kernel.h` inside seven compute shaders (`-V --target-env vulkan1.3`), `gs_draw.comp` with the whole kernel
(triangles, sprites, lines, points, sampling, CLUT, tests, blending; 196,616 bytes of SPIR-V). One change was needed:
`GSK_U64(x)` pasted a suffix (`x##ul`), which glslang's preprocessor rejects ("'##' : not supported for these tokens");
the macro is now `uint64_t(x)` and every use writes `ul` itself (the same 64-bit constants in C++ and GLSL). The C++ side
was re-proven after the change: `er276_softfloat_tests` (default mode, all 16 MXCSR modes) 13,190,180,352 cases, 0
differences. No other subset rule was broken (ER-276's renames held).

### 36.2 The Vulkan host on this machine (design Q10)

Logged at every start (`[er277]` lines):

| What | Value |
|---|---|
| Loader | 1.4.341 |
| Device | 0: NVIDIA GeForce RTX 3050 (0x10DE / 0x2582, discrete), API 1.4.341, driver NVIDIA 610.47, conformance 1.4.3.3; the only device listed |
| Queue | family 2 (compute + transfer, no graphics: flags 0xE) |
| Layers the loader knows (11) | VK_LAYER_NV_optimus, NV_present, reshade, EOS_Overlay, RTSS, OW_OVERLAY, OW_OBS_HOOK, VALVE_steam_overlay, VALVE_steam_fossilize, OBS_HOOK, ROCKSTAR_GAMES_social_club |
| **Active layers (7)** | **VK_LAYER_NV_optimus, NV_present, reshade, RTSS, OW_OVERLAY, OW_OBS_HOOK, OBS_HOOK** (the loader's answer to `vkEnumerateDeviceLayerProperties`; that it lists exactly the active implicit layers is a reading of the loader, Unconfirmed) |
| Q10 | with these seven active, the start-up self-test, the replay matrix and the fuzzer show 0 differences; no layer needed disabling (`VK_LOADER_LAYERS_DISABLE` stays the fallback) |
| Start-up | the first start after a build takes about 90 s (the driver compiles the soft-float pipelines; ER-277's first run: 1 min 35 s), later starts about 2.4 s for a whole replay of the title capture (the driver's own shader cache) |

Third-party code: Vulkan-Headers (Apache-2.0 OR MIT), volk (MIT) and glslang (BSD-3 / BSD-2 / MIT / Apache-2.0; its Bison
parser GPL-3.0-or-later with the Bison exception; a build-time tool only), all pinned to `vulkan-sdk-1.4.341.0`
through FetchContent, all compatible with GPL-3.0; nothing vendored; no Vulkan SDK installed.

### 36.3 How the non-draw commands stay exact

- One queue, a full memory barrier between every two commands: the reference's stream order. Every write changes only
  the bits the reference's write changes (atomic AND / OR on the word: C24 / Z24 keep the top byte, the 4-bit formats
  the other nibble), so invocations that write other bits of a word cannot disturb each other.
- **Uploads** (ER-253's rules: the first pixel of a call at the transfer state's x / y, later ones from the pixel
  index; T4 pairs from the pixel index; the dropped tail; x / y left where the reference leaves them) run one
  invocation per pixel only when the host proves the call's pixels pairwise disjoint: every pixel's x / page width below
  the buffer's pages per row, and the rectangle's unwrapped page span within 4 MiB (inside a page the swizzle table is one
  to one; a block base that is not page aligned only adds a constant). Otherwise one invocation writes them in order.
- **Local-to-local**: two-phase (read all, then write all) only if a walk of the copy in the reference's order finds no
  read of bytes written earlier in the copy and no byte written twice; else one invocation copies pixel by pixel. The
  game's per-frame `T8 128 x 127` shift (SBP = DBP, DIR 3) passes the walk and runs two-phase.
- **Local-to-host**: packed on the GPU at `TRXDIR = 1` (one invocation per output byte), waited for at the first
  `ConsumeLocalToHostBytes` or state save (its timeline value).
- **Clears**: one invocation per pixel under the upload's disjointness rule, else in order; the answer is Software's
  static rule.
- **CLUT loads**: the CLD decision and CBP0 / CBP1 on the host; the load itself in one invocation through the shared
  kernel's `gsk_clutLoad`, reading through the GPU's page cache record (eager: a miss copies the page), into a new CLUT
  version (1,024 slots).
- **Coherence**: the frontend's 4 MiB buffer is the host mirror the CPU-kernel draws use. Each 8 KiB page is "both",
  "host newer" (a draw or WriteVram) or "GPU newer" (a GPU command, its page set taken from its rectangle and the next
  page); host-newer pages are uploaded before any GPU command, GPU-newer pages read back before any draw or host read.
  The CLUT version and the page cache record move between the GPU and the draw engine (a `GSCpuBackend` in ER-276's
  kernel mode) through its "CPU1" blob. `SnapshotVram`, the presenter page snapshot and `SaveCaptureState` read the GPU
  buffer; `LoadCaptureState` and the frontend's copy after it make every page host newer. With `PS2X_GS_THREAD=check`
  the mirror is kept whole after every call, because ER-141's check compares it with the Software shadow.
- The two ER-145 sites in `gs_frontend.cpp` (the latch's `dynamic_cast<GSCpuBackend *>` and the `kEr145SnapshotPages`
  ring command) call three new `GSRasterBackend` functions; GSCpuBackend implements them with its ER-145 functions.

### 36.4 The start-up self-test

At every start, before the backend is used; any difference and Hardware refuses to start (Software runs, with the
reason):

| Part | What | Result here |
|---|---|---|
| a | soft float on the GPU (`gs_sftest.comp`): 16,384 cases over 19 operations x 8 MXCSR modes (edge values, close exponents, random bits) against the same header in C++ | 0 differences |
| b | the shared kernel's ordered draw on the GPU (`gs_draw.comp`, one invocation): 96 random primitives (all types, frame / Z / texture formats, tests, blending, CLUT, the ER-270 / ER-200 / ER-143 flags, 8 MXCSR values) on random local memory, CLUT and page cache, against the same kernel on the CPU | local memory, page cache record and CLUT equal |
| c | this backend against Software (`GSCpuBackend`) on the same random local memory, through the interface: uploads in nine formats (tails shorter than a pixel, odd block bases, aliasing page rows, the game's scrolling texture), four local-to-local copies (the game's DIR 3 shift, disjoint, overlapping, T4), five local-to-host transfers consumed in pieces, five clears (masks, CT16, CT24, wider than the buffer), CLUT loads (CSM1 / CSM2, CLD 1-4, a skip, a stale cache page), TEXFLUSH, two CPU-kernel draws around a GPU CLUT load from the drawn page, WriteVram / ReadVram, Reset, LoadCaptureState; local memory, the state blob and the transfer state compared at each of 56 steps | equal |

Negative control: with every upload forced onto the parallel path (the disjointness rule removed), the self-test failed
at step 8 (the bw 1 upload whose page rows alias) and Hardware refused to start; the fuzzer (36.6) failed at step 137
of a `--big` run. Reverted. (The first version of part c had both aliasing uploads inside one page row, where nothing
collides, and missed the planted error; they now span two page rows.)

### 36.5 Replay matrix

`er142_gs_replay` over all 29 readable captures (ER-142's 5, ER-141's 2, ER-200's 3 format-1, ER-270's 6, ER-276's 13),
Software and Hardware, `PS2X_GS_THREAD` 0 / 1 / check x `PS2X_SPRITE_FLIP` 1 / 0 x `PS2X_GS_EXACT_CONSTANT` 1 / 0, plus
`PS2X_GS_RASTER=0`: 754 replays (`C:\rs\recomp\work_er277\scripts\matrix.sh`, final binary):

| Result | Count |
|---|---|
| Hardware / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Check-mode replays (ER-141's Software shadow) with a mismatch | **0 of 232** (Hardware's 116 included) |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Hardware replays that fell back to Software | 0 (every one logged `renderer: hardware`) |
| Latch mismatches against the live run | the same on both renderers: ER-274's known latch in `gs_20261128_145024_2` (every setting) and `gs_20261129_173512_0` with patch 24 off (it was captured with patch 24 on), as in spike 35.3 |

**Software unchanged**: the replay tool built before ER-277 (`work_er277\pre\er142_gs_replay.exe`) and the new build
with `PS2X_GS_RENDERER` unset give the same end VRAM and presented frames in 261 of 261 replays (29 captures x thread
0 / 1 x sprite fix x exact constant, plus the original rasteriser).

### 36.6 Fuzzer

`er276_gs_fuzz --hw --xfer` (`scripts/fuzz_campaign.sh`): Software and the Hardware backend on two copies of the same
random 4 MiB, the same random primitives, CLUT loads, TEXFLUSHes, uploads (every format, tails, 1-4 pieces),
local-to-local copies (every DIR, same and other buffers), local-to-host transfers (bytes compared), clears (answers
compared) and single-pixel writes; local memory (Hardware's through `SnapshotVram`, from the GPU buffer), the state blob
and the transfer state compared after every step or every N-th (`--every`, so pages stay on one side in between):

| Runs | Steps | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Differences |
|---|---|---|---|---|---|---|
| exact constant 1 / 0 x sprite flip 1 / 0 x ER-143 on / off, seeds 101-108, every 25 steps | 8 x 100,000 | 623,670 | 64,513 | 15,872 | 95,945 | 0 |
| every step, seeds 121 / 122 (all switches on / off) | 2 x 20,000 | 31,279 | 3,136 | 798 | 4,787 | 0 |
| `--big` (large primitives and transfers), seeds 131 / 132, every 10 | 2 x 20,000 | 31,299 | 3,232 | 760 | 4,709 | 0 |
| `--mx game` (the game's MXCSR values), seed 141, every 25 | 100,000 | 78,265 | 7,912 | 2,023 | 11,800 | 0 |
| **campaign total** | **980,000** | **764,513** | **78,793** | **19,453** | **117,241** | **0** |
| earlier runs: seed 1 (every step) and seed 2 (every 50) | 50,000 | 39,097 | 3,996 | 1,022 | 5,885 | 0 |

The fuzzer's `--hw` is the comparison ER-278 needs: when draws move to the GPU, the same runs compare the GPU draw with
Software.

### 36.7 Replay times (Unconfirmed as a speed figure: draws still run on the CPU)

`scripts/timing.sh`, default settings (GS thread on), one replay at a time, replay time without start-up:

| Capture | Software ms | Hardware ms |
|---|---|---|
| ER-141 corridor / beach | 38 / 41 | 429 / 538 |
| ER-276 save room / beach / pause Options | 17 / 35 / 14 | 270 / 599 / 289 |
| ER-276 cutscene (ship) / (Cain in the boat) | 46 / 71 | 767 / 1,454 |
| ER-200 Agetec movie / FMV / FromSoftware logo | 354 / 425 / 422 | 2,662 / 3,679 / 1,488 |
| ER-276 title / memory-card load | 10 / 11 | 40 / 113 |

Hardware is 4-20 times slower here, as expected for this card: every draw runs the integer soft-float kernel on one CPU
core (5-24x Software, spike 35.3), and every switch between a GPU command and a draw waits for the GPU. In the corridor
capture the game's one local-to-local copy per frame (the DIR 3 shift) ran two-phase and all its uploads in parallel;
the ordered fallbacks counted are the self-test's own aliasing cases. Speed is ER-278 to ER-281's work.

### 36.8 Files

- Recomp: `patches/er277_gs_vulkan.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 27,
  `tools/recomp/ER-277_gs_vulkan.md`, `tools/recomp/build_er277.bat`, this section.
- Patch 27's files (in `game_build\ps2xRuntime`): new `include/runtime/gs/gs_gpu_backend.h`,
  `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `shaders/gs/gs_common.glsl` and seven `.comp`;
  changed `CMakeLists.txt`, `include/runtime/gs/gs_backend.h`, `gs_cpu_backend.h`, `src/lib/gs/gs_frontend.cpp`,
  `src/lib/gs/gpu/er276_kernel_backend.inl`, `gs_softfloat.h`, `gs_exact_kernel.h`, `tools/er276_gs_fuzz.cpp`.
- Outside git: `C:\rs\recomp\work_er277\` (`a\` files before the change, `pre\` the tools before it, `deps\` the pinned
  clones, `scripts\`, `matrix_final.txt`, `matrix_pre.txt`, `fuzz_campaign.txt` + `fuzz_logs\`, `timing.txt`, `bin\`
  soft-float re-test, `spv\`).

### 36.9 Not verified / Unconfirmed / Unofficial

- The live game in Hardware mode (no run; ER-280's live proof). The game exe is rebuilt with patch 27, Software default.
- GPU draws: only the self-test's 96 ordered draws run the kernel on the GPU (ER-278).
- That `vkEnumerateDeviceLayerProperties` lists exactly the active implicit layers (a reading of the loader).
- Other GPUs and drivers (one NVIDIA GPU here); the 90 s first-start pipeline compile is this driver's behaviour.
- The design's 1 KiB CLUT slots are 2 KiB here (one 16-bit entry per word); a layout choice, not a semantic one.
- Struct padding in the "CPU1" blob's transfer fields is not compared (as ER-141's check and the fuzzer skip it).
- Unofficial labels: `GSGpuBackend`, `PS2X_GS_RENDERER`, `PS2X_GS_HW_DEVICE`, `PS2X_GS_HARDWARE`, page states "both /
  host newer / GPU newer", CLUT version, page cache record, ordered path, two-phase.

## 37. ER-278: the Hardware renderer's draws on the GPU, equal to Software (ER-144's build card c) (Sun 29 Nov - Tue 1 Dec 2026)

Written by ER-278 (Opus 5.5, high), Sun 29 Nov 2026 from 23:35 Eastern to Tue 1 Dec 13:31 Eastern (paused several times on
LuciDin's and DISP-07's word, for the machine's lag and after each GPU driver reset: Mon 00:13 - 03:16, 03:17 - 04:38,
07:21 - 15:06, 18:00 - 18:10, 18:33 - Tue 02:57, 03:21 - 04:06, 04:49 - 09:47). Question (design `docs/gs_compute_design.md` 4.3,
4.5, 5.2, 6.1 step 3): can the shared kernel draw every primitive on the GPU, one dispatch per primitive in GS order,
with Software's results bit for bit? **Short answer: yes, 0 differences anywhere** (377 of 377 Hardware / Software pairs in the replay matrix,
240,000 fuzz steps on the final build and 820,000 on earlier ones). The twenty-eighth local patch `er278_gs_gpu_draw.patch`
(inside the Hardware renderer, which stays off by default) moves the draws from patch 27's CPU kernel onto the GPU: a
triangle or sprite whose pixels cannot interact through memory runs one pixel per invocation, everything else runs the
reference's loop literally on the GPU, and the texture page cache record follows design 4.5. Software is unchanged and
the default; patch 27's CPU-kernel draws stay selectable (`PS2X_GS_HW_DRAW=cpu`). On the way the card met the Windows
GPU timeout (five driver resets and one context-switch exception, 37.7), which now bounds every single-thread dispatch
and every submission. Change:
`tools/recomp/ER-278_gs_gpu_draw.md`.

### 37.1 The kernel in per-pixel form

`gs_exact_kernel.h`'s triangle and sprite are split into a set-up, a per-row and a per-pixel function with the same
operations in the same order for every pixel; the ordered draw runs them in the reference's loops. Every soft-float
operation is a pure function of its operands and the MXCSR bits, so a row's factors computed once per pixel equal
those computed once per row. Re-proven on the CPU against Software (`er276_gs_fuzz` without `--hw`): seeds 501
(200,000 steps), 502 (100,000, ER-143 off), 503 (30,000, `--big`): 296,895 primitives, 0 differences.

### 37.2 One primitive, one dispatch

The record (GskState and three vertices with the thread's MXCSR) comes from `Er278Record`, the code the CPU kernel
draws from. The host runs the kernel's own set-up for the box (a dropped or empty primitive reads and writes nothing:
skipped) and decides:

| Path | When | Shader |
|---|---|---|
| parallel | a triangle or sprite; frame CT32 / CT24 / CT16 / CT16S; with ZTE a Z format Z32 / Z24 / Z16 / Z16S; frame and Z rectangles disjoint pixel by pixel (x below FBW x 64, page span within 4 MiB, patch 27's rule); frame and Z pages apart; no page of the conservative texture set among them | `gs_draw_par.comp`: one pixel per invocation, frame / Z accesses atomic, texels read straight from local memory |
| ordered | everything else (lines, points, other formats, aliasing, feedback; and a primitive whose page cache record is stale, decided on the GPU or, for a large one, by the host after reading the check back) | `gs_draw.comp`: one invocation, the reference's loops, eager page cache; triangles and sprites in ranges of 256 pixel indices of the box (row-major, the reference's order) per dispatch, lines and points whole |

The texture set is the rectangle from 0 to the largest coordinate each wrap mode can return (REPEAT / CLAMP size - 1,
REGION_CLAMP MAX, REGION_REPEAT MIN | MAX), each page and the next. In the replay of the ER-141 beach capture 23,119 of
23,130 draws take the parallel path (4 ordered by feedback, 7 empty).

### 37.3 The texture page cache record

Reads before a primitive's first miss return the record's copy, which differs from local memory only if the record is
stale (design 4.5). A textured parallel primitive: if the host cannot prove the record fresh (or its page outside the
primitive's texture set), `gs_draw_aux.comp` mode 0 compares the 8 KiB copy with local memory on the GPU. For a
primitive of up to 1,024 pixels the GPU decides: if the record is stale the parallel dispatch returns and conditional
ordered dispatches draw it (no wait). For a larger one the host reads the answer back at once (one wait) and records
only the path that applies (otherwise a full-screen sprite would carry about 1,100 conditional dispatches that almost
always do nothing). After it, mode 1
sets the record to the page of the last read in the reference's read order (`((pixel index + 1) << 9) | page`, one
`atomicMax` per invocation) with a copy of local memory: the copy taken at the last miss equals local memory because
nothing the primitive writes is read. The host's "fresh" state: TEXFLUSH and Reset make it fresh (no page); any write to
a page the record can be on makes it possibly stale; an ordered primitive with feedback makes it possibly stale; a
loaded capture's record is compared with local memory once the frontend has copied memory in.

### 37.4 The start-up self-test, part (d)

The backend's draw path on part (b)'s random state and 96 primitives plus eight designed sprites (a textured one, an
untextured one writing its texture page so the record goes stale, the textured one again, which must read the stale
copy, one with feedback, one more, then another write to that page and a large textured sprite twice, for the
host-wait path): 104 primitives (30 parallel, 71 ordered, 3 empty, 15 checks, 2 waited, both stale and drawn by the ordered path),
local memory and the record equal to the same kernel on the CPU. On a difference it replays in lockstep and names the first differing
primitive and its path.

### 37.5 Fuzzer

`er276_gs_fuzz --hw --xfer` (Hardware with GPU draws against Software; `--akernel`: against the CPU kernel directly;
`--spread`: frame, Z and textures apart so most primitives take the parallel path):

| Build | Runs | Steps | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Differences |
|---|---|---|---|---|---|---|---|
| **final** (Tue 1 Dec 11:46 - 13:19, one GPU job) | seed 131 `--big` and 132 `--big --spread` (every 10); 141 `--mx game --spread`; 151 `--akernel --spread`; 152 `--akernel` with every switch off (every 25) | 240,000 | 187,065 | 19,224 | 4,860 | 28,851 | **0** |
| 32,768-pixel ordered chunks, no submission budget (Mon 04:59 - 06:28) | seeds 101-108 (exact constant x sprite flip x ER-143 on / off, half `--spread`, 100,000 each, every 25), 121 (20,000, every step) | 820,000 | 639,795 | 65,652 | 16,259 | 98,294 | 0 |
| 2,048-pixel chunks | seed 122 (`--spread`, 20,000, every step) | 20,000 | 15,639 | 1,554 | 418 | 2,389 | 0 |
| 256-pixel chunks, before the large-check wait | seed 131 `--big` with dispatch timing (37.7) | 20,000 | 15,667 | 1,616 | 375 | 2,342 | 0 |

The earlier builds draw with the same semantics; they differ only in how the ordered path is split into dispatches
and submissions (and, for the first two, in the stale check of large primitives). The 32,768-pixel build's other runs
(seeds 131, 132 at first; 141, 151, 131, 132 on the 2,048 build) were cut short by the GPU resets of 37.7, which the
fuzzer caught as differences after VK_ERROR_DEVICE_LOST; their results are not counted.

**Negative controls** (a separate build tree, `game_build\out\neg`, plants switched by environment variables that
existed only there; the source was reverted and checked by SHA-1): the feedback rule removed, so feedback primitives
take the parallel path: the fuzzer found a difference at step 0 (self-test part (d) did not: its feedback sprite came
out equal); the stale check removed: self-test part (d) caught it at primitive 98 and Hardware refused to start.

### 37.6 Replay matrix

`er142_gs_replay` over all 29 readable captures, Software and Hardware, `PS2X_GS_THREAD` 0 / 1 / check x
`PS2X_SPRITE_FLIP` 1 / 0 x `PS2X_GS_EXACT_CONSTANT` 1 / 0, plus `PS2X_GS_RASTER=0`: 754 replays
(`C:\rs\recomp\work_er278\scripts\matrix.sh`, the final build, one GPU job, Tue 1 Dec 09:47 - 11:46):

| Result | Count |
|---|---|
| Hardware / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Check-mode replays (ER-141's Software shadow) with a mismatch | **0 of 232** (Hardware's 116 included) |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Hardware replays that fell back to Software | 0 (every one logged `renderer: hardware`) |
| Latch mismatches against the live run | the same on both renderers, as in spikes 35.3 and 36.5: ER-274's known latch in `gs_20261128_145024_2` (every setting) and `gs_20261129_173512_0` with patch 24 off (captured with it on) |

**Software unchanged**: the replay tool built before ER-278 (`work_er278\pre\er142_gs_replay.exe`) and the final
build with `PS2X_GS_RENDERER` unset give the same end VRAM and presented frames in 261 of 261 replays.

Earlier, partial runs on builds without the submission budget (37.7) are kept as `matrix_prebudget.txt` (691 lines:
338 of 340 pairs equal, the 2 others being the two replays a GPU reset hit) and `matrix_aborted.txt`.

### 37.7 The Windows GPU timeout (five driver resets) and the dispatch and submission budgets

Windows resets the GPU when one dispatch runs for about 2 s (TDR; System log `nvlddmkm` event 153; every Vulkan device
on the machine then returns VK_ERROR_DEVICE_LOST). The ordered path runs on one GPU thread, and soft float there costs
about **0.2 ms per pixel** (`PS2X_GS_HW_TIMING`, new: each dispatch alone in a submission, host-timed):

| Build | Ordered pixels per dispatch | What happened |
|---|---|---|
| first | 32,768 (row ranges) | Mon 06:29:12 and 06:29:30: two resets in `--big` fuzz runs (seeds 131, 132); the fuzzer caught the garbage |
| second | 2,048 (row ranges); self-test (b) one primitive per dispatch | Mon 07:19:51: a third reset with four fuzz jobs sharing the GPU; DISP-07's watchdog (`work_er278\scripts\watchdog.ps1`) stopped every GPU job at 07:20:02 |
| measured (2,048, one job, seed 131, 9,000 steps, Mon 15:07) | | worst dispatch per pipeline: ordered draw 545 ms (38,574 dispatches, mean 25 ms; all 199 dispatches over 100 ms were ordered draws); ER-277's ordered clear 94 ms, copy 58 ms, upload 32 ms; parallel draw 7.4 ms; aux 1.7 ms; CLUT 7.4 ms |
| 256 | ranges of pixel indices (a single wide row is split too) | `--big` seed 131, 20,000 steps, one job, timing on: 0 differences; worst dispatch: ordered draw 77 ms (585,452 dispatches, none over 100 ms), parallel 4.2 ms, ER-277's clear / copy / upload 95 / 57 / 33 ms |
| 256, 3 jobs (Tue 03:20) | | `nvlddmkm` event 13, "Graphics FECS Exception: Logging error 0x2" (the context-switch unit); watchdog stop |
| 256, one job (Tue 04:48) | | event 153 twice, 5 s apart, on the first two Hardware replays of `gs_20261123_171551_2` (ER-142's menu capture) |
| final: 256 plus a submission budget | | that capture 5 s, equal to Software; the whole matrix and the fuzz runs on one job with no driver event |

**The submission, not the dispatch, is what Windows times.** A CPU-only dry run (`PS2X_GS_HW_DRYRUN=<file>`, new:
every dispatch, copy, fill and submit written to a file, nothing sent to the GPU, the self-test skipped) of
`gs_20261123_171551_2` showed 13 submissions for the whole capture, one of them holding 1,120 ordered-path dispatches
(two large sprites drawn by the ordered path because their frame and Z pages overlap): about 57 s of GPU work in one
submission, although each dispatch takes about 50 ms. The backend submitted only at sync points (readbacks, latches,
flushes); ER-277's CPU draws used to force a sync around nearly every draw, so it never met this. **Fix:** the Vulkan
host estimates the work it records (an ordered draw 0.25 ms per pixel of its range, a whole primitive 50 ms, any other
dispatch 5 ms) and submits without waiting once the estimate passes 300 ms (`kSubmitBudgetMs`): 256 submissions in
the dry run, the worst estimated at 320 ms. The commands keep their order on the one queue, and every dispatch starts
with a full barrier whose scope covers everything submitted earlier, so results cannot change. The 03:20 context-switch
exception fits the same picture (one process holding the GPU for tens of seconds while two others wait; Unconfirmed).
DISP-07's watchdog (`work_er278\scripts\watchdog.ps1`: any new `nvlddmkm` event or VK_ERROR_DEVICE_LOST in a run log
stops every GPU job) stopped the runs within 15 s each time.

A lost device is logged (`[er278] vkQueueSubmit / vkWaitSemaphores: VK_ERROR_DEVICE_LOST`) but not yet acted on
(DISP-07 noted the Software fallback on ER-280). ER-277's ordered transfers stay one invocation per command (94 ms
worst here); a very large ordered clear could in principle approach the limit (Unconfirmed; 0 ordered clears in the
gameplay captures).

### 37.8 Check mode

ER-277 pulled the GPU's pages into the host mirror after every call when `PS2X_GS_THREAD=check`, which with GPU draws
makes every draw wait (the beach capture's check replay ran over 23 minutes with the GPU shared). The frontend reads
local memory directly only in ER-141's check, right after a drain (`er141ShadowSyncUnlocked`, `er141CheckStateUnlocked`);
it now calls `Er278SyncHostMirror` there (a no-op for Software) and the backend pulls only then: 154 s with the GPU
shared, 0 mismatches.

### 37.9 Replay times (Unconfirmed as speed figures: one dispatch per primitive, a full barrier between commands)

`scripts/timing.sh`, default settings (GS thread on), one replay at a time with the GPU otherwise idle, replay time
without start-up (Tue 1 Dec 13:19 - 13:28):

| Capture (spike 35's names) | Software ms | Hardware ms |
|---|---|---|
| ER-141 corridor / beach | 37 / 40 | 1,380 / 5,990 |
| ER-270's six beach captures | 22 - 47 | 4,144 - 8,033 |
| ER-276 title / story text / story picture (boat) | 9 / 8 / 8 | 1,300 / 3,181 / 4,800 |
| ER-276 cutscene captures (six: story picture to cutscene, cutscene start, ship x 2, boat, Cain in the boat) | 40 - 66 | 3,616 - 8,429 |
| ER-276 memory-card load / save room / beach / pause Options | 11 / 16 / 33 / 14 | 3,532 / 661 / 4,409 / 4,616 |
| ER-142 menus 0 / 1 / 2 / 3, corridor (4) | 31 / 35 / 22 / 31, 49 | 709 / 1,014 / 4,926 / 1,209, 1,781 |
| ER-200 Agetec movie / FMV / FromSoftware logo | 348 / 410 / 401 | 146,068 / 171,948 / 30,273 |

Hardware is about 40 to 420 times slower than Software here, as a renderer with one dispatch per primitive, a full barrier
between commands and soft float on every pixel must be: per draw, a few dispatches of tens of microseconds each; the
movie captures send their full-screen sprites down the ordered path (the conservative feedback rule: their texture
set overlaps their frame), about 0.2 ms per pixel on one GPU thread. Batching (ER-279's passes and binning) and the
hardware-float path (ER-281) are where speed comes from; tightening the texture set to the sampled coordinates
(ER-279's page tracker) moves the movie sprites to the parallel path.

### 37.10 Files

- Recomp: `patches/er278_gs_gpu_draw.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 28,
  `tools/recomp/ER-278_gs_gpu_draw.md`, this section.
- Patch 28's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_draw_par.comp`, `gs_draw_aux.comp`; changed
  `CMakeLists.txt`, `include/runtime/gs/gs_backend.h`, `gs_cpu_backend.h`, `src/lib/gs/gs_frontend.cpp`,
  `src/lib/gs/gpu/gs_exact_kernel.h`, `gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `er276_kernel_backend.inl`,
  `shaders/gs/gs_common.glsl`, `gs_draw.comp`, `tools/er276_gs_fuzz.cpp`.
- Outside git: `C:\rs\recomp\work_er278\` (`a\` files before the change, `pre\` the tools before it, `scripts\`,
  `logs\`, fuzz results, `matrix.txt`, `matrix_pre.txt`, `timing.txt`, `PAUSE.md`); `game_build\out\neg\` the
  negative-control build.

### 37.11 Not verified / Unconfirmed / Unofficial

- The live game in Hardware mode (ER-280). The game exe is rebuilt with patch 28, Software default.
- Other GPUs and drivers; the TDR budget is sized for this RTX 3050 (0.2 ms per pixel on one thread).
- First start of a new exe: about 4 minutes (the driver compiles the soft-float pipelines; ER-277: 90 s); ER-295.
- The submission budget's cost model is an estimate (measured 0.2 ms per ordered pixel here, budgeted 0.25); a slower
  GPU needs a larger margin.
- Self-test part (d)'s feedback sprite did not catch the planted feedback-rule error (the fuzzer did, at step 0).
- Unofficial labels: `PS2X_GS_HW_DRAW`, `PS2X_GS_HW_TIMING`, `PS2X_GS_HW_DRYRUN`, submission budget, parallel path, ordered path, fresh record, stale check,
  `Er278Record`, `Er278SyncHostMirror`.

## 38. ER-279: passes, 32 x 32 tiles, the page tracker and the pass-level page cache, equal to Software (ER-144's build card d) (Tue 1 Dec 2026)

Written by ER-279 (Opus 5.5, high), Tue 1 Dec 2026 from 14:02 Eastern. Question (design `docs/gs_compute_design.md` 4.5,
5.1-5.3): can the Hardware renderer draw many primitives per dispatch, in passes of 32 x 32 tiles, with Software's
results bit for bit, and how fast is it? **Short answer: yes, exactly (377 of 377 replay pairs, 410,000 fuzz steps, 0 differences; the title capture's counters as ER-276 predicted), 5-26 times faster than ER-278 on gameplay (100-500 times on movies and title) but still 4-17 times slower than Software there.** The twenty-ninth local patch
`er279_gs_passes.patch` (inside the Hardware renderer, which stays off by default) replaces ER-278's one dispatch per
primitive with passes; ER-278's per-primitive path stays selectable (`PS2X_GS_HW_DRAW=prim`) and still draws what a
pass cannot take. Software is unchanged and the default. Change: `tools/recomp/ER-279_gs_passes.md`.

### 38.1 Passes and the page tracker (design 5.1, 5.3)

A pass is a run of consecutive triangles and sprites with one frame / Z target (ER-276's count mode's key: FBP, FBW,
frame psm, and ZBP / Z psm when Z is read or written). The host (the GS thread) admits a primitive only when its
pixels cannot reach another pixel's bytes or a texel another primitive of the pass reads:

| Check | Rule | Else |
|---|---|---|
| format, box | triangle or sprite, frame CT32 / CT24 / CT16 / CT16S, Z format when ZTE (ER-278's sets), box inside 0..2047 | ER-278's per-primitive path |
| pixel ownership | frame and Z rectangles pixel-disjoint (x below FBW x 64, page span within 4 MiB), frame and Z pages apart | ER-278's per-primitive path |
| feedback | no texture page among its frame / Z pages | ER-278's per-primitive path |
| target | the pass's key | new pass (break "target") |
| RAW / WAR | no page it reads written earlier in the pass; no page it writes read earlier | new pass |
| pass-level ownership | frame pages against the pass's Z pages and back, the pass's page span within 4 MiB | new pass ("alias") |
| budget | at most 128 primitive boxes on any 8 x 8 block of the pass (the per-invocation work bound, 38.6), 16,384 primitives, 16 M stale-lead pixels, 512 CLUT loads | new pass ("budget") |

Page sets are conservative. Two refinements against ER-278: the next page is counted only for a block base that is not
page aligned (checked at start against the eight page tables: every block-0 entry stays inside its page cell), and a
sprite's texture pages come from the coordinates it samples (38.3).

Commands that arrive while a pass is open are recorded at once and so run before the pass's raster: an upload,
local-to-local copy or clear only when it touches no page the pass reads or writes (else the pass closes first,
"transfer"), a CLUT load only when it reads no page the pass writes ("CLUT") and the page cache rule of 38.4 allows it,
a TEXFLUSH by the same rule. Readbacks, latches, snapshots, state saves and loads, resets, ReadVram / WriteVram close
the pass ("sync").

### 38.2 Binning and the tile raster (design 5.2)

The host bins each admitted primitive by its box (the shared kernel's own set-up, run on the host: the reference's
loop range) into the 32 x 32 tiles it meets; each tile's list holds primitive indices in GS order. At the close the
records (the 96-word record, the set-up, CLUT version, box), tile headers and lists go into the pass buffer (32 MiB,
binding 7). `gs_tile.comp`: four workgroups of 16 x 16 per tile, one invocation per pixel, the tile's list in order, and
for each primitive whose box holds the pixel the same per-pixel function as the reference's loop. Exact because no
other invocation touches the pixel's frame / Z bits and no texel read in the pass is written in it.

### 38.3 Sprite texture pages from the sampled coordinates

ER-278 took a primitive's whole texture rectangle (0 to the largest coordinate its wrap mode can return), so the movie
captures' full-screen sprites, whose texture rectangle reaches into their own frame, all took the one-thread ordered
path (146-172 s per replay). A sprite's sample coordinate depends only on its column (u) or row (v), through the
kernel's own steps: tx = (x - X0 + 0.5) / W, texUf = tx du + u0, then for FST the 1/16 fixed point clamped to 0..0xFFFF
and back, for STQ / texW and x texW (folded or not as the kernel does), then the nearest truncation or the bilinear
floor and floor + 1. Every step is non-decreasing in its operand under one rounding mode (FTZ and DAZ keep the order;
the multiply by du reverses it when du < 0), so over the box's columns u lies between its values at the first and the
last column, computed on the host with the same soft-float functions. The narrowing is refused (the whole rectangle is
used) if any step meets NaN, an infinity, a conversion outside int32 or a column difference that wraps. The wrap mode
then maps the interval: REPEAT to one or two intervals modulo the (power of two) size, or the whole size; CLAMP and
REGION_CLAMP monotonically; REGION_REPEAT keeps ER-278's [0, MIN | MAX]. Triangles keep ER-278's rectangle. Result:
every movie, logo and menu sprite is narrowed (dry runs: no sprite kept the whole rectangle), and no capture sends a
primitive to the per-primitive path for feedback any more.

### 38.4 The pass-level page cache record and the stale lead (design 4.5)

Inside a pass no page a primitive reads is written, so after the pass's first miss every read returns local memory,
and the record the pass leaves is the page of its last read with a copy of local memory: each primitive's last read,
as ((pixel index + 1) << 9) | page, goes into a per-primitive key (atomicMax per subgroup), and after the raster
`gs_pass_aux.comp` mode 1 takes the last primitive with a key and copies that page into the record (or leaves the
record if nothing read). Before the first miss, reads of the record's page P0 return its copy C0, which differs from
memory only if the record is stale. The host keeps ER-278's "fresh" tracking; a textured primitive admitted while the
record may be stale and may be read (its page set meets the record's possible pages) makes the pass a stale-lead
pass. Before its raster the GPU then decides, with no host wait (ER-278 waited for large primitives):
`gs_pass_aux.comp` mode 0 (is C0 different from memory and P0 in the pass's texture page set) and `gs_lead.comp`,
which follows the read addresses of every textured primitive of the pass with the kernel (nothing written) and finds
the first read in GS order whose page is not P0: the first such primitive and, per primitive, the key (pixel index << 2
| read number) of its first such read. The raster serves the reads before it from C0 (and counts them, and those that
differ from memory); if no read leaves P0 the record keeps C0. A CLUT load or TEXFLUSH that arrives inside a pass sets
the record itself before the raster runs, which is only right when the pass's earlier primitives do not depend on the
record: allowed in a pass with no stale-lead candidate (and a CLUT load only if the record is fresh or the load cannot
read its page), after which the lead counts from the next primitive; otherwise the pass closes first ("cache order").

### 38.5 The named test: the title capture

ER-276's count mode (`PS2X_GS_KERNEL=count`, spike 35.4) predicted for `er276\gs_20261128_203143_0`: 12 primitives
(11 touching memory), 64 stale reads (draw 3, a CT32 sprite at TBP 6720: reads 0-63 before its first miss), 0
ordered-path triggers, 11 passes with breaks target 2 / transfer 8 / sync 1. ER-279's Hardware replay (default
settings): **11 passes, breaks target 2 / transfer 8 / sync 1, 11 tile primitives (1 empty), 0 on the per-primitive
path, 64 reads served from the record's copy, 64 of them stale**; end VRAM = live (479747a7...), presented frames
e36944ec..., equal to Software. ER-278 had 3 of these primitives on the ordered path (2 by the next-page alias rule, 1
by the texture rectangle) and 6 stale checks, all waited for on the host. Not compared: stale CLUT entry reads (0
predicted; CLUT loads run ER-277's literal path, which has no counter).

### 38.6 Dispatch and submission bounds (the Windows GPU timeout)

ER-278's rules stay: about 300 ms of estimated work per submission (`kSubmitBudgetMs`), ordered draws in 256-pixel
ranges. New: a tile workgroup's longest invocation is bounded by the most primitive boxes on one 8 x 8 block of the
pass (at most 128) times the time of one full soft-float pixel; first GPU runs used a diagnostic cap of 8 and 32
(`PS2X_GS_HW_BLOCKCAP`) with every dispatch timed alone (`PS2X_GS_HW_TIMING`, now measured with GPU timestamps): the
worst tile dispatch at cap 32 took 31 ms against 22 ms estimated with 0.6 ms per pixel, so the estimate is 1.0 ms per
pixel (128 ms at the full cap). The raster is split into dispatches of tiles whose total-work estimate stays under
120 ms; the stale-lead finder is bounded by 16 M pixels per pass (64 per invocation at most); ER-277's ordered clears,
copies and uploads now run 32,768 items per dispatch (ER-278 measured up to 95 ms for a whole one). Diagnostics:
`PS2X_GS_HW_PIPECACHE=<file>` keeps the driver's compiled pipelines between runs (first compile 347 s, then 0.02 s;
results cannot change; ER-295 owns the shipped answer) and a dry run creates no pipelines.

### 38.7 Replay matrix

`er142_gs_replay` over all 29 readable captures, Software and Hardware (the passes), `PS2X_GS_THREAD` 0 / 1 / check x
`PS2X_SPRITE_FLIP` 1 / 0 x `PS2X_GS_EXACT_CONSTANT` 1 / 0, plus `PS2X_GS_RASTER=0`, plus one replay per capture of ER-278's
per-primitive path (`PS2X_GS_HW_DRAW=prim`, default settings): 783 replays (`scripts/matrix.sh`, the final build, one GPU
job, Tue 1 Dec 17:41 - 18:10; the same on the build before the TEXFLUSH fix, 15:01 - 15:36, `matrix_prefix.txt`):

| Result | Count |
|---|---|
| Hardware (passes) / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| ER-278's per-primitive path / Software pairs | **29 of 29** |
| Check-mode replays (ER-141's Software shadow) with a mismatch | **0 of 232** (Hardware's 116 included) |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Hardware replays that fell back to Software | 0 |
| Latch mismatches against the live run | the same on both renderers, as in spikes 35-37: ER-274's latch in `gs_20261128_145024_2` (every setting), `gs_20261129_173512_0` with patch 24 off |

**Software unchanged**: the Software lines equal ER-278's final matrix (the same tool before ER-279) in 377 of 377.

Passes per capture (CPU-only dry runs of the final build: the host decisions are the same as on the GPU) against ER-276's count mode (passes under its SF rules):

| Capture | ER-276 count: passes (target / transfer / sync) | ER-279: passes (target / transfer / sync / budget / cache order / other) | tile primitives | per-primitive path |
|---|---|---|---|---|
| `gs_20261124_162033_0` | 8 (2 / 0 / 6) | 32 (2 / 0 / 7 / 23 / 0 / 0) | 9625 | 0 |
| `gs_20261124_162129_1` | 8 (1 / 2 / 5) | 89 (1 / 2 / 5 / 64 / 17 / 0) | 23123 | 0 |
| `base_agetec` | 34 (0 / 0 / 34) | 40 (0 / 0 / 34 / 0 / 6 / 0) | 40 | 0 |
| `base_fmv` | 40 (0 / 0 / 40) | 40 (0 / 0 / 40 / 0 / 0 / 0) | 40 | 0 |
| `base_fromlogo` | 317 (0 / 265 / 52) | 317 (0 / 265 / 52 / 0 / 0 / 0) | 360 | 0 |
| `gs_20261128_142734_0` | 8 (1 / 2 / 5) | 49 (1 / 2 / 5 / 24 / 17 / 0) | 14635 | 0 |
| `gs_20261128_142743_1` | 7 (1 / 1 / 5) | 81 (1 / 2 / 5 / 56 / 17 / 0) | 22252 | 0 |
| `gs_20261128_142806_2` | 6 (0 / 1 / 5) | 18 (0 / 2 / 4 / 12 / 0 / 0) | 6873 | 0 |
| `gs_20261128_145011_0` | 5 (1 / 2 / 2) | 20 (1 / 2 / 2 / 15 / 0 / 0) | 11187 | 0 |
| `gs_20261128_145019_1` | 7 (1 / 1 / 5) | 60 (1 / 2 / 4 / 36 / 17 / 0) | 16866 | 0 |
| `gs_20261128_145024_2` | 4 (1 / 0 / 3) | 101 (1 / 1 / 2 / 80 / 17 / 0) | 14548 | 0 |
| `gs_20261128_203143_0` | 11 (2 / 8 / 1) | 11 (2 / 8 / 1 / 0 / 0 / 0) | 11 | 0 |
| `gs_20261128_203155_1` | 1 (0 / 0 / 1) | 1 (0 / 0 / 1 / 0 / 0 / 0) | 1 | 0 |
| `gs_20261128_203231_2` | 7 (3 / 1 / 3) | 110 (3 / 1 / 3 / 30 / 73 / 0) | 30569 | 0 |
| `gs_20261128_203243_3` | 7 (3 / 1 / 3) | 120 (3 / 1 / 3 / 39 / 74 / 0) | 32685 | 0 |
| `gs_20261129_173200_0` | 1 (0 / 0 / 1) | 1 (0 / 0 / 1 / 0 / 0 / 0) | 1 | 0 |
| `gs_20261129_173315_1` | 5 (0 / 2 / 3) | 112 (0 / 1 / 4 / 43 / 64 / 0) | 25527 | 0 |
| `gs_20261129_173512_0` | 6 (0 / 2 / 4) | 105 (0 / 2 / 4 / 25 / 74 / 0) | 29861 | 0 |
| `gs_20261129_173522_1` | 6 (0 / 1 / 5) | 116 (0 / 1 / 5 / 36 / 74 / 0) | 32624 | 0 |
| `gs_20261129_173536_2` | 5 (0 / 1 / 4) | 129 (0 / 1 / 4 / 76 / 48 / 0) | 23216 | 0 |
| `gs_20261129_173731_0` | 41 (0 / 40 / 1) | 46 (0 / 35 / 1 / 0 / 9 / 1) | 57 | 1 |
| `gs_20261129_173742_1` | 3 (1 / 0 / 2) | 4 (1 / 0 / 2 / 1 / 0 / 0) | 1647 | 0 |
| `gs_20261129_173806_2` | 5 (1 / 2 / 2) | 47 (1 / 2 / 2 / 25 / 17 / 0) | 15355 | 0 |
| `gs_20261129_173814_3` | 163 (0 / 162 / 1) | 173 (0 / 141 / 1 / 0 / 30 / 1) | 198 | 1 |
| `gs_20261123_171518_0` | 6 (1 / 0 / 5) | 7 (1 / 0 / 5 / 1 / 0 / 0) | 1727 | 0 |
| `gs_20261123_171536_1` | 9 (3 / 0 / 6) | 11 (3 / 0 / 6 / 2 / 0 / 0) | 4163 | 0 |
| `gs_20261123_171551_2` | 124 (0 / 121 / 3) | 203 (0 / 60 / 2 / 0 / 140 / 1) | 237 | 1 |
| `gs_20261123_171601_3` | 4 (0 / 0 / 4) | 8 (0 / 0 / 4 / 4 / 0 / 0) | 3388 | 0 |
| `gs_20261123_171619_4` | 19 (0 / 10 / 9) | 41 (0 / 10 / 10 / 19 / 2 / 0) | 10051 | 0 |

The movies, the logo, the title and most menus have ER-276's passes or a few more; gameplay has many more, from the
per-block work bound (budget) and from CLUT loads arriving inside stale-lead passes (cache order: gameplay runs with a
record the host cannot prove fresh, so nearly every gameplay pass is checked). No gameplay capture puts a primitive on
the per-primitive path any more (ER-278: 4 to 1,650 per capture, by its conservative feedback and alias rules); three
menu captures still send one each (38.10).

### 38.8 Fuzzer

`er276_gs_fuzz --hw --xfer` (Hardware with the passes against Software, or against the CPU kernel with `--akernel`). ER-278's
modes give the passes one primitive each (every primitive has its own random target), so a new mode `--runs N` holds the
frame / Z target, scissor and offset for runs of 1..N primitives over a shared area, takes textures from eight shared
slots and aims half the uploads, copies and CLUT sources at those slots: passes of many overlapping primitives, every
kind of pass break, CLUT loads and TEXFLUSHes inside passes, and stale records met by the stale lead. Final build, one
GPU job (`C:\rs\recomp\work_er279\fuzz_campaign.txt`, Tue 1 Dec 15:53 - 17:41):

| Seed | Switches (exact / flip / ER-143) | Mode | Steps (compared every) | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Differences |
|---|---|---|---|---|---|---|---|---|
| 201 | 1 / 1 / 1 | `--runs 40` | 100,000 (25) | 77,994 | 8,038 | 2,010 | 11,958 | 0 |
| 202 | 1 / 1 / 1 | `--runs 40 --big` | 20,000 (10) | 15,683 | 1,556 | 393 | 2,368 | 0 |
| 203 | 1 / 1 / 1 | `--runs 200` | 50,000 (50) | 38,997 | 3,996 | 969 | 6,038 | 0 |
| 204 | 0 / 0 / 0 | `--runs 40 --akernel` | 50,000 (25) | 38,920 | 4,022 | 968 | 6,090 | 0 |
| 205 | 1 / 1 / 1 | `--runs 40 --mx game` | 50,000 (25) | 39,088 | 3,929 | 984 | 5,999 | 0 |
| 206 | 0 / 1 / 0 | `--spread` | 50,000 (25) | 39,040 | 4,080 | 1,007 | 5,873 | 0 |
| 207 | 1 / 0 / 1 | `--big --spread` | 20,000 (10) | 15,644 | 1,621 | 381 | 2,354 | 0 |
| 208 | 0 / 0 / 0 | (plain) | 50,000 (25) | 39,006 | 4,087 | 985 | 5,922 | 0 |
| 209 | 1 / 1 / 1 | `--runs 12` | 20,000 (1) | 15,605 | 1,646 | 416 | 2,333 | 0 |
| **total** | | | **410,000** | **319,977** | **32,975** | **8,113** | **48,935** | **0** |

**One bug found and fixed on the way** (15:43, seed 201, step 20,099): local memory equal, but the page cache record's
bytes differed while both records named no page. A TEXFLUSH inside a pass after textured primitives was recorded at once
and so ran before their raster: TEXFLUSH keeps the record's bytes, which in the reference are then the copy of the last
page those primitives read, on the GPU still the pre-pass copy. Invisible in the frames (the next read misses either
way) but part of the state the capture and check mode compare. Found with two new diagnostics (`--trace-from`,
`PS2X_GS_HW_PASSLOG`); fixed by closing the pass before such a TEXFLUSH ("cache order"). Seed 201 then passed its 100,000
steps; the matrix of 38.7 was run again on the fixed build.

### 38.9 Negative controls

A separate build tree (`game_build\out\neg`), plants switched by environment variables that existed only there, the
source restored afterwards and checked by SHA-1:

| Plant | Caught by |
|---|---|
| the RAW / WAR checks removed | fuzzer `--runs 40`, seed 301, step 549 (the record differs) |
| the stale lead removed (no primitive is a lead candidate) | the title capture (end VRAM 76009622... instead of the live 479747a7...) and self-test part (e) (2,241 bytes differ: Hardware refuses to start) |
| sprite texture page sets emptied | fuzzer `--runs 40`, seed 302, step 294 |

Self-test part (e) first missed the removed stale lead: its later sprites redrew the pixels the lead had decided, from
a fresh record. Each round now draws into its own frame pages and the last sprite below the two before it; then it
catches the plant (ER-278's self-test (d) had the same kind of gap, ER-303).

### 38.10 Speed

`scripts/timing.sh`, default settings (GS thread on), one replay at a time, Tue 1 Dec 18:11 - 18:13 with the GPU otherwise
nearly idle (2-13 % before the run; other software used it at 67-76 % around 15:00, which doubled replay times then);
replay time without start-up; GPU busy = the sum of each submission's GPU time from timestamps (overlaps removed). Every
Hardware replay here ended with Software's end VRAM and presented frames (the final build's last check, besides 38.7).

| Capture | Software ms | Hardware ms (ER-279) | GPU busy ms | Hardware ms (ER-278) | ER-279 / Software |
|---|---|---|---|---|---|
| ER-141 corridor | 39 | 252 | 222 | 1,380 | 6.5x |
| ER-141 beach | 40 | 377 | 392 | 5,990 | 9.5x |
| Agetec movie | 354 | 368 | 162 | 146,068 | 1.0x |
| FMV | 426 | 468 | 190 | 171,948 | 1.1x |
| FromSoftware logo | 410 | 278 | 61 | 30,273 | 0.7x |
| ER-270 beach 1 | 47 | 312 | 279 | 8,033 | 6.6x |
| ER-270 beach 2 | 48 | 383 | 347 | 5,817 | 8.0x |
| ER-270 beach (far cliff) | 42 | 179 | 155 | 4,144 | 4.2x |
| ER-270 beach 4 | 41 | 218 | 203 | 5,349 | 5.3x |
| ER-270 beach 5 | 37 | 310 | 298 | 7,062 | 8.4x |
| ER-270 beach 6 | 22 | 385 | 368 | 5,064 | 17.4x |
| title | 9 | 8 | 4 | 1,300 | 0.9x |
| story text | 8 | 6 | 2 | 3,181 | 0.8x |
| story picture to cutscene | 46 | 560 | 533 | 8,429 | 12.2x |
| cutscene (ship) | 42 | 603 | 581 | 8,106 | 14.5x |
| story picture (boat) | 9 | 12 | 8 | 4,800 | 1.4x |
| cutscene (Cain in the boat) | 67 | 648 | 623 | 5,430 | 9.7x |
| cutscene start | 54 | 557 | 520 | 8,395 | 10.3x |
| cutscene (ship) 2 | 46 | 581 | 592 | 8,146 | 12.7x |
| cutscene (boat) | 64 | 635 | 613 | 3,616 | 9.9x |
| memory-card load | 11 | 3524 | 3520 | 3,532 | 322.7x |
| save room | 16 | 66 | 56 | 661 | 4.0x |
| beach (ER-276) | 33 | 257 | 277 | 4,409 | 7.7x |
| pause Options | 15 | 4598 | 4593 | 4,616 | 312.1x |
| ER-142 menu 0 | 32 | 86 | 61 | 709 | 2.7x |
| ER-142 menu 1 | 36 | 152 | 124 | 1,014 | 4.2x |
| ER-142 menu 2 | 22 | 4793 | 4779 | 4,926 | 217.1x |
| ER-142 menu 3 | 31 | 137 | 112 | 1,209 | 4.4x |
| ER-142 corridor | 51 | 256 | 212 | 1,781 | 5.0x |

**What it means.** One dispatch per primitive with a full barrier between them was ER-278's bound; passes remove it:
Hardware is now 5-26 times faster than ER-278 on gameplay and 100-500 times on the movies, logo, title and story screens, at Software's speed on the
movies, faster on the FromSoftware logo and the title. On gameplay and the cutscene it is still **4-17x slower than
Software** (GPU busy 155-623 ms per capture against Software's 22-67 ms GS-thread replay): the GPU raster itself is the
bound, the soft-float pixel. Estimate from the corridor: about 0.5 ms of lane time per box pixel against ER-278's 0.2 ms on
one GPU thread alone, i.e. little latency hiding (the kernel's register use) and about a third of the lanes of a warp
busy on small triangles. One try to raise lane use (each invocation skipping to its next covered primitive) was 3x
slower (divergent per-lane loops) and was reverted. The design's lever is the hardware-float path (ER-281). **The card's
aim (below Software's GS-thread ms on gameplay captures) is not met.** Three menu captures stay as slow as on ER-278
(3.5-4.8 s): each has one full-screen (640 x 224) textured primitive whose conservative page sets meet its own frame /
Z pages, so ER-278's one-thread path draws it in 560 dispatches (ER-276's exact count found no real feedback there).

### 38.11 Files

- Recomp: `patches/er279_gs_passes.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 29,
  `tools/recomp/ER-279_gs_passes.md`, this section.
- Patch 29's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_tile.comp`, `gs_lead.comp`, `gs_pass_aux.comp`;
  changed `CMakeLists.txt`, `shaders/gs/gs_common.glsl`, `gs_clear.comp`, `gs_copy.comp`, `gs_upload.comp`,
  `src/lib/gs/gpu/gs_exact_kernel.h`, `gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `tools/er276_gs_fuzz.cpp`.
- Outside git: `C:\rs\recomp\work_er279\` (`a\` the files before the change, `pre\` the tools before it, `scripts\`,
  `logs\`, `matrix.txt`, `matrix_prefix.txt`, `matrix_agg.txt`, `fuzz_campaign.txt`, `fuzz_logs\`, `timing.txt`,
  `dry_all.txt`, `pass_table.txt`, `speed_table.txt`, `pipecache.bin`, `PAUSE.md`); `game_build\out\neg\` the
  negative-control build.

### 38.12 Not verified / Unconfirmed / Unofficial

- The live game in Hardware mode (ER-280); other GPUs and drivers.
- The speed aim on gameplay (38.10): not met; the per-pixel lane-time figures are estimates from one capture.
- The dispatch bounds: the tile estimate (1.0 ms per box pixel per invocation, 128 boxes per 8 x 8 block) is measured on
  one capture at cap 32 with this GPU otherwise idle; under heavy use by other software a dispatch takes longer (the
  margin to the 2 s limit is about 5-8x on these estimates: worst raster estimate 142 ms, worst submission 427 ms). No
  driver event in this card's GPU runs.
- Stale CLUT entry reads are not counted on the Hardware renderer (CLUT loads run ER-277's literal path).
- The three menu primitives on the per-primitive path (38.10): which page set meets which (not read out).
- Triangles keep the whole texture rectangle; CLUT loads inside a stale-lead pass close it (gameplay pays passes).
- Unofficial labels: pass, tile raster, stale lead, stale-lead candidate, cache order, `PS2X_GS_HW_BLOCKCAP`,
  `PS2X_GS_HW_PIPECACHE`, `PS2X_GS_HW_PASSLOG`, `--runs`, `--trace-from`, `submitTile`, `flushPass`.

## 39. ER-281: the hardware-float path of the Hardware renderer, proven equal to soft float (ER-144's build card f) (Tue 1 - Wed 2 Dec 2026)

Written by ER-281 (Opus 5.5, high), Tue 1 Dec 2026 from 20:53 Eastern to Wed 2 Dec 14:00 Eastern (paused by
LuciDin 21:56 - 22:27, 22:29 - 22:33, 23:00 - 23:57 and Wed 00:02 - 11:35). Question (design `docs/gs_compute_design.md`
4.2 and open question Q6; ER-279's speed finding, 38.10): where does the soft-float (SF) tile raster spend its time,
and can the same per-pixel arithmetic run on the GPU's own fp32 / fp64 units (HF) with the same bits, fast enough to
bring gameplay below Software? **Short answer: yes. Every HF operation equals SF in 544.5 G cases on the GPU (0
mismatches, both rounding modes, run twice with different seeds), the fuzzer 460,000 steps 0 differences, the replay matrix 377 of 377 Hardware / Software pairs equal with HF (check mode 0 mismatches);
the gameplay raster is 30-50 times faster than SF, and the Hardware renderer's GPU time is below Software's replay time
on 20 of 23 gameplay and cutscene captures (the other three 1.03-1.07x). What bounds it now is CLUT loads (ER-277's
one-invocation path, about 0.17 ms each) and per-pass fixed costs, not the arithmetic.** The thirtieth local patch
`er281_gs_hardfloat.patch` (inside the Hardware renderer, which stays off by default; `PS2X_GS_HW_ARITH=hf`, default
`sf`) adds the HF raster; ER-279's SF raster is unchanged (its SPIR-V is byte-identical) and stays the default and the
reference; Software is unchanged and the default. Change: `tools/recomp/ER-281_gs_hardfloat.md`.

### 39.1 Where the soft-float raster's time goes (the brief's step 1)

The driver's own statistics (VK_KHR_pipeline_executable_properties, new diagnostic `PS2X_GS_HW_PIPESTATS`; NVIDIA
RTX 3050, driver 610.47; "local" and "shared" are the driver's local-memory and shared-memory figures, read as spills:
no shader here declares shared memory):

| Pipeline | Registers | Binary | Local / shared memory |
|---|---|---|---|
| `gs_tile` (ER-279, SF) | 80 | 3.2 MB | 112 bytes per thread / 33 KB per workgroup of 256 (about 132 bytes per thread) |
| `gs_draw_par` (ER-278, SF) | 80 | 3.7 MB | 80 bytes / 8.4 KB per workgroup of 64 |
| `gs_tile_defer` (ER-281, SF) | 72 | 3.2 MB | 176 bytes / 6.9 KB per workgroup of 64 |
| `gs_tile_hf_rte` / `_rtz` (ER-281, HF) | 128 | 267 / 261 KB | none |

The SF kernel is fully inlined integer code: a 3.2 MB binary, far beyond the SMs' instruction caches, with spills.
That fits ER-278's 0.2 ms per pixel on one GPU thread and ER-279's 0.5 ms of lane time per box pixel: latency
(instruction fetch, spills), not arithmetic throughput (a reading: there is no profiler on this machine, so the split
is Unconfirmed). Occupancy: SF 80 registers plus the shared-memory spill (about 3 workgroups of 256 per SM); HF 128
registers (2 workgroups of 256 per SM, a third of the warp slots), no spill. Per dispatch (`PS2X_GS_HW_TIMING`, the
ER-141 corridor): the raster took about 235 ms in SF and 5.2 ms in HF; with HF the replay's GPU time is about 34 ms,
of which about 27 ms are its 157 CLUT loads (one invocation each, a 512-entry slot copy and, on a cache miss, an 8 KiB
page copy).

### 39.2 The HF operations and why each gives the SSE bits

`shaders/gs/gs_hardfloat.glsl` replaces the shared kernel's per-pixel soft-float calls by name (`#define`), so
`gs_exact_kernel.h` compiles unchanged into HF code. A primitive is drawn by HF only in the pipeline of its rounding
mode (MXCSR RC nearest or toward zero, FTZ = DAZ = 0; SPIR-V float controls RoundingModeRTE / RoundingModeRTZ and
SignedZeroInfNanPreserve for 32- and 64-bit floats; every result `precise`, so no fused multiply-add). Vulkan makes
add, sub and mul correctly rounded in that mode; it promises neither denormals on this GPU
(`shaderDenormPreserveFloat32 = false`) nor a correctly rounded division. So:

| Operation | HF | Why it equals SSE |
|---|---|---|
| add, sub, mul (binary32 and binary64) | the GPU's own, every result noted | the range rule: with operands zero or 2^-100..2^101 (2^-900..2^901) a non-zero exact sum is normal; a product is normal or noted out of range (a zero from two non-zero operands included). A pixel with any result out of range is drawn by SF |
| div | the GPU's quotient as a candidate, corrected by exact integer comparisons (24 x 24-bit products) with the dividend: toward zero the largest q with q x B <= A, to nearest the q between the midpoints, ties even | exact by construction; a zero divisor, a candidate far out or more than 4 steps goes to SF |
| compares | the GPU's | exact for values in range |
| (int)float, (u32)double | written out: truncation in range, the integer indefinite outside | exact for any input |
| (float)int | the GPU's | exact for \|i\| <= 2^24 and INT_MIN; others go to SF |
| floorf, float to double | the GPU's | exact for values in range |

Design Q6 asked for a written bound proving that inputs inside host thresholds never meet a subnormal intermediate.
It is replaced by a local rule checked at run time on every result, with the pixel drawn by SF when it fails: no
global bound is needed, and nothing is left for Fable. The host checks every float input of a primitive's pixel path
(record word 121); glslang keeps one width per execution mode, so the host adds the 32-bit float-control modes to the
HF modules before creating them (`er281AddFloatControls32`, logged with the module's new SHA-256).

### 39.3 Per-operation proof (`er281_hf_optest`, on the GPU, both rounding modes)

Each case: operands from a generator, the HF operation and the SF operation (ER-276's, proven equal to the CPU's SSE
in every MXCSR mode, spike 35.2) on the GPU, and, unless HF marked the case for SF, the bits must be equal. Generators:
random over the range and a little beyond, every exponent pair 25..229 with random mantissas, near cancellation (add /
sub) or power-of-two scaled operands (mul / div), a division sweep over every dividend mantissa, every bit pattern
(unary binary32 operations) or every int32, binary64 random including widened floats and integer-valued z.
Two full runs (seeds 2811 and 2812, Wed 13:32 - 13:33 for the second, 70 s of GPU time):

| Operation | Generators | Cases (both modes) | Marked for SF | Outside the precondition | Mismatches | Marked and different | Division candidate not SSE |
|---|---|---|---|---|---|---|---|
| add32 | random, exponent pairs, near cancellation / scaled | 64982876160 | 509130356 | 2988017486 | **0** | 0 | - |
| sub32 | random, exponent pairs, near cancellation / scaled | 64982876160 | 509139437 | 2988017462 | **0** | 0 | - |
| mul32 | random, exponent pairs, near cancellation / scaled | 64982876160 | 15093540285 | 2771042610 | **0** | 0 | - |
| div32 | random, exponent pairs, near cancellation / scaled, div mantissa sweep | 133702352896 | 15952757672 | 2771040396 | **0** | 13782020 | 0 |
| gt32 | random, exponent pairs, near cancellation / scaled | 64982876160 | 0 | 2988021610 | **0** | 0 | - |
| ge32 | random, exponent pairs, near cancellation / scaled | 64982876160 | 0 | 2988016350 | **0** | 0 | - |
| toI32 | every pattern | 8589934592 | 0 | 0 | **0** | 0 | - |
| fromI32 | every pattern | 8589934592 | 8522825724 | 0 | **0** | 0 | - |
| floor32 | every pattern | 8589934592 | 0 | 1845493756 | **0** | 0 | - |
| toF64 | every pattern | 8589934592 | 0 | 1845493756 | **0** | 0 | - |
| add64 | binary64 random | 17179869184 | 10496 | 359057812 | **0** | 0 | - |
| mul64 | binary64 random | 17179869184 | 2385138392 | 359057812 | **0** | 0 | - |
| toI64 | binary64 random | 17179869184 | 0 | 0 | **0** | 0 | - |

Total per run: **544,516,079,616 cases, 0 mismatches** (both runs). "Outside the precondition" are operands out of
range, which the kernel never feeds an HF operation unmarked. Negative control: `--swap-mx` (the SF side in the other
rounding mode) gives 31 M mismatches in a 1/256 run, in every rounding-dependent operation, binary32 and binary64:
both pipelines really run their declared mode, the host-added 32-bit modes included.

Evidence counters (second run): **the GPU's own division was correctly rounded in all 133.7 G division cases** (the
correction never changed a result on this driver), and **marked cases whose HF bits differ occur only for division**
(zero divisors, quotients out of range: 6.9 M per mode); for add, sub and mul every marked (out-of-range) result still
matched SSE, so this driver keeps fp32 denormals in practice. The range rule and the division correction are therefore
portability guards here, required by Vulkan's promises, not by this GPU.

**Start-up self-test** (new): with HF on, the backend first runs these shaders on 1,048,576 cases of every operation
and generator in both modes (44,040,192 cases, a few milliseconds); any mismatch keeps the raster on SF. That is what
protects another GPU or driver.

### 39.4 The HF raster, deferral and passes

A pass whose primitives the host cleared draws its tiles with `gs_tile_hf_rte` or `gs_tile_hf_rtz` (ER-279's tile
raster with the HF operations). A pixel that meets a primitive the host did not clear, or a result out of range,
writes nothing for that primitive and goes on a deferred list (pixel and list position, scratch); `gs_tile_defer`
(SF, indirect) draws it from that primitive on, right after, in the same pass. Exact because inside a pass no pixel
affects another (ER-279's page tracker): a pixel's primitives only need to run in GS order on that pixel, and the
last-read keys (atomicMax) and stale-lead counters (sums) do not depend on which dispatch adds them. With HF on a pass
also breaks where the rounding mode changes. Both dispatches keep ER-279's soft-float estimate for the submission
budget (neither can take longer). CPU-only dry runs of the 29 captures: **every tile primitive cleared for HF**,
0-4 rounding-mode breaks per capture. Over the timing
replays of all 29 captures, **79,771,482 pixel-primitive pairs were drawn in HF and none deferred**.

### 39.5 Fuzzer

`er276_gs_fuzz --hw --xfer` with `PS2X_GS_HW_ARITH=hf` (Hardware against Software, or the CPU kernel with
`--akernel`), one GPU job, watchdog armed (seed 401 Tue 21:44 - 21:55, the others Wed 11:36 - 13:26; the build of
these runs differs from the final one only by the start-up self-test, which runs before any command):

| Seed | Switches (exact / flip / ER-143) | Mode | Steps (compared every) | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Pairs drawn in HF | Deferred (host flag / range) | Drawn in SF after a deferral | Differences |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 401 | 1 / 1 / 1 | `--runs 40 --mx game` | 100000 (25) | 78056 | 7960 | 1980 | 12004 | 19186891 | 2474203 / 22545 | 2712648 | 0 |
| 403 | 0 / 0 / 0 | `--runs 40 --akernel --mx game` | 50000 (25) | 38870 | 4027 | 1046 | 6057 | 10157647 | 1338044 / 10696 | 1451884 | 0 |
| 404 | 1 / 1 / 1 | `--runs 200` | 50000 (50) | 39057 | 3969 | 998 | 5976 | 5810299 | 2412514 / 4468 | 3072687 | 0 |
| 405 | 0 / 1 / 0 | `--spread --mx game` | 50000 (25) | 39105 | 3943 | 1003 | 5949 | 9878411 | 1238154 / 10545 | 1248699 | 0 |
| 406 | 1 / 0 / 1 | `--big --spread` | 20000 (10) | 15589 | 1637 | 400 | 2374 | 22355491 | 3322365 / 14111 | 3336476 | 0 |
| 407 | 0 / 0 / 0 | `(plain)` | 50000 (25) | 38999 | 3983 | 1042 | 5976 | 4797083 | 548693 / 2299 | 550992 | 0 |
| 408 | 1 / 1 / 1 | `--runs 12 --mx game` | 20000 (1) | 15619 | 1582 | 419 | 2380 | 3806852 | 569854 / 5059 | 574913 | 0 |
| 409 | 1 / 1 / 1 | `--runs 40` | 100000 (25) | 77933 | 8090 | 1946 | 12031 | 11272146 | 4307781 / 11604 | 5543175 | 0 |
| 402 | 1 / 1 / 1 | `--runs 40 --big --mx game` | 20000 (10) | 15639 | 1581 | 413 | 2367 | 39700137 | 5210163 / 61598 | 5610654 | 0 |
| **total** | | | **460,000** | **358,867** | **36,772** | **9,247** | **55,114** | **126,964,957** | **21,421,771 / 142,925** | **24,102,128** | **0** |

The random MXCSR modes (half of the steps outside `--mx game`) and random float bit patterns exercise the host flag
and the deferral; out-of-range results (143 K) exercise the guard and the SF redraw from the middle of a tile list.

### 39.6 Negative controls

Plants in the separate tree `game_build\out\neg` (the source restored afterwards and checked by SHA-1):

| Plant | Result |
|---|---|
| A: the range guard off (`hf_bad()` always false) | not caught: fuzz 5,000 steps, corridor, cutscene, title all equal. Expected on this driver: no capture ever has a result out of range, and out-of-range fp32 results still match SSE here (39.3) |
| B: the division uncorrected (the GPU's quotient used) | not caught: the same runs equal. Expected: this driver's division is correctly rounded (39.3, 133.7 G cases) |
| C: the host picks the other rounding-mode pipeline for every HF pass | not caught: fuzz 5,000 steps, corridor and cutscene equal. **A finding**: a one-ulp difference in a float intermediate almost never reaches the kernel's 8-bit colours, fog and integer z, so the fuzzer and the replay matrix prove the logic but are nearly blind to ulp-level errors; that is what the per-operation proof (and the start-up self-test) is for |
| D: floorf as truncation | caught: the start-up self-test's pass-path part (ER-279's (e)) found a difference and the Hardware renderer refused to start (the corridor fell back to Software; the fuzzer could not create its backend) |

### 39.7 Replay matrix

`er142_gs_replay` over all 29 readable captures, Software and Hardware with the HF raster (`hwhf`), `PS2X_GS_THREAD`
0 / 1 / check x `PS2X_SPRITE_FLIP` 1 / 0 x `PS2X_GS_EXACT_CONSTANT` 1 / 0, plus `PS2X_GS_RASTER=0`, plus one replay per
capture of ER-279's SF raster (`hwsf`, default settings): 783 replays (`scripts/matrix.sh`, the final build, one GPU job,
Wed 2 Dec 13:34 - 13:56, no driver event):

| Result | Count |
|---|---|
| Hardware (HF raster) / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Hardware (ER-279's SF raster) / Software pairs | **29 of 29** |
| Check-mode replays (ER-141's Software shadow) with a mismatch | **0 of 232** (HF's 116 included) |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Hardware replays that fell back to Software | 0 |
| HF replays with a deferred pixel | 0 of 377 (every pixel drawn in HF) |
| Latch mismatches against the live run | the same on both renderers, as in spikes 35-38: ER-274's latch in `gs_20261128_145024_2` (every setting), `gs_20261129_173512_0` with patch 24 off |

**Software unchanged**: the Software lines equal ER-279's final matrix (the same tool before ER-281) in 377 of 377.

### 39.8 Speed

`scripts/timing.sh`, default settings (GS thread on), one replay at a time, Tue 1 Dec 22:27 - 22:29 and 22:34 - 22:35
with the GPU otherwise idle (5-6 % before); replay time without start-up; GPU busy from timestamps. Every row has the
same end-VRAM SHA-256 and presented-frames digest on all three renderers.

| Capture | Software ms | Hardware SF ms (GPU busy) | Hardware HF ms (GPU busy) | HF GPU / Software | hashes |
|---|---|---|---|---|---|
| ER-141 corridor | 41 | 280 (248) | 66 (34) | 0.82x | equal |
| ER-141 beach | 43 | 441 (463) | 57 (26) | 0.60x | equal |
| Agetec movie | 390 | 472 (229) | 402 (147) | 0.38x | equal |
| FMV | 462 | 644 (288) | 429 (119) | 0.26x | equal |
| FromSoftware logo | 448 | 342 (76) | 338 (44) | 0.10x | equal |
| ER-270 beach 1 | 56 | 456 (402) | 67 (22) | 0.39x | equal |
| ER-270 beach 2 | 58 | 489 (450) | 60 (24) | 0.41x | equal |
| ER-270 beach (far cliff) | 44 | 204 (180) | 36 (12) | 0.28x | equal |
| ER-270 beach 4 | 39 | 268 (252) | 27 (13) | 0.32x | equal |
| ER-270 beach 5 | 40 | 394 (381) | 45 (23) | 0.57x | equal |
| ER-270 beach 6 | 24 | 436 (415) | 48 (26) | 1.07x | equal |
| title | 13 | 10 (4) | 8 (3) | 0.20x | equal |
| story text | 11 | 13 (2) | 11 (1) | 0.11x | equal |
| story picture to cutscene | 62 | 671 (640) | 67 (38) | 0.61x | equal |
| cutscene (ship) | 43 | 742 (720) | 66 (45) | 1.04x | equal |
| story picture (boat) | 9 | 14 (9) | 10 (6) | 0.64x | equal |
| cutscene (Cain in the boat) | 71 | 766 (741) | 70 (41) | 0.58x | equal |
| cutscene start | 57 | 673 (634) | 73 (40) | 0.70x | equal |
| cutscene (ship) 2 | 47 | 697 (715) | 71 (40) | 0.84x | equal |
| cutscene (boat) | 71 | 761 (738) | 65 (42) | 0.59x | equal |
| memory-card load | 12 | 4130 (4124) | 4142 (4135) | 349.24x | equal |
| save room | 18 | 82 (72) | 21 (12) | 0.66x | equal |
| beach (ER-276) | 35 | 318 (350) | 37 (23) | 0.66x | equal |
| pause Options | 16 | 5266 (5259) | 5286 (5281) | 321.28x | equal |
| ER-142 menu 0 | 35 | 103 (77) | 40 (11) | 0.31x | equal |
| ER-142 menu 1 | 41 | 207 (175) | 48 (17) | 0.43x | equal |
| ER-142 menu 2 | 29 | 5688 (5672) | 5723 (5705) | 194.97x | equal |
| ER-142 menu 3 | 34 | 175 (151) | 37 (14) | 0.41x | equal |
| ER-142 corridor | 53 | 317 (272) | 103 (54) | 1.03x | equal |

**What it means.** The HF raster removes the soft-float pixel as the bound: gameplay and cutscene GPU time drops from
72-741 ms (SF on this run) to 12-54 ms, below Software's GS-thread replay on 20 of 23 gameplay and cutscene captures
(the three others at 1.03-1.07x: ER-270 beach 6, cutscene (ship), ER-142 corridor). What bounds it now: **CLUT loads**
(ER-277's one-invocation path, about 0.17 ms each: 64-179 per gameplay capture, e.g. about 30 of the ER-142
corridor's 54 ms) and **per-pass fixed costs** (barriers, blob copies and record kernels for 17-130 passes per capture,
ER-305). The movies and logo were already near Software and stay there (their cost is uploads and the presenter
snapshot); the three menu captures stay at 4-6 s in both arithmetics (one full-screen primitive each on the
one-thread path, ER-304). Hardware replay time (host and GPU) is still above Software on most gameplay captures
(HF 27-103 ms against 24-71): the host's pass building and the per-readback waits are ER-280's.

### 39.9 Files

- Recomp: `patches/er281_gs_hardfloat.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 30,
  `tools/recomp/ER-281_gs_hardfloat.md`, this section.
- Patch 30's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_hardfloat.glsl`, `gs_tile_hf.glsl`,
  `gs_tile_hf_rte.comp`, `gs_tile_hf_rtz.comp`, `gs_tile_defer.comp`, `gs_hftest.glsl`, `gs_hftest_rte.comp`,
  `gs_hftest_rtz.comp`, `tools/er281_hf_optest.cpp`; changed `CMakeLists.txt`, `shaders/gs/gs_common.glsl`,
  `src/lib/gs/gpu/gs_exact_kernel.h`, `gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`.
- Outside git: `C:\rs\recomp\work_er281\` (`a\` the files before the change, `pre\` the tools before it, `scripts\`,
  `logs\`, `optest_full.txt`, `optest_full2.txt`, `fuzz_campaign_401.txt`, `fuzz_campaign3.txt`, `fuzz_logs\`,
  `matrix.txt`, `matrix_agg.txt`, `timing.txt`, `speed_table.txt`, `dry_all.txt`, `neg*\`, `neg_logs\`,
  `pipecache.bin`, `NOTES.md`, `PAUSE.md`).

### 39.10 Not verified / Unconfirmed / Unofficial

- The live game in Hardware mode (ER-280); other GPUs and drivers (the start-up self-test is the guard).
- The split of the SF raster's time between instruction fetch, spills and occupancy (no profiler; 39.1 is a reading
  of the driver's statistics).
- Ulp-level errors are nearly invisible to the fuzzer and the matrix (39.6 C); HF's ulp exactness rests on the
  per-operation proof (two runs of 544.5 G cases) and the start-up self-test.
- The register count of the HF tile shader (128) limits occupancy; not tuned (the raster is no longer the bound).
- Unofficial labels: SF, HF, range rule, deferred list, rounding-mode break, `PS2X_GS_HW_ARITH`,
  `PS2X_GS_HW_PIPESTATS`, `PS2X_GS_HW_PIPESTATS_ONLY`, `er281_hf_optest`, `hfSelfTest`.

## 40. ER-313: CLUT loads in parallel in the Hardware renderer, equal to Software (ER-281 follow-up 1) (Wed 2 Dec 2026)

Written by ER-313 (Opus 5.5, high), Wed 2 Dec 2026, from 14:43 to 19:26 Eastern. Question (ER-281's finding,
39.8): with the hardware-float raster, the Hardware renderer's GPU time is bounded by CLUT loads. Patch 27's
`gs_clut.comp` does each load on one GPU thread (a 512-entry slot copy and an 8 KiB page copy on a cache miss, about
0.17 ms per load, 64-179 loads per gameplay capture). Can one load be one workgroup, with the same bits as the
reference? **Short answer: yes.**
- One load now takes 0.007 ms instead of 0.17 ms (GPU timestamps).
- The ER-142 corridor's GPU time drops from 43 to 14 ms (54 ms in ER-281's run). The card expected about 25 ms
  (Unconfirmed); this is better.
- With the GPU otherwise idle, every gameplay and cutscene capture's GPU time is now below Software's replay time,
  at 0.10x to 0.68x. Only the three menu captures are still above (ER-304).
- Proofs: the replay matrix (812 replays) has 377 of 377 Hardware / Software pairs equal. The fuzzer ran 350,000
  steps with 0 differences, including 161,348 stale CLUT entry reads. The start-up self-test has new stale-lead steps,
  and all eight planted errors were caught.

The thirty-first local patch `er313_gs_clut_parallel.patch` is an EX option inside the Hardware renderer, which stays
off by default. Inside it the parallel load is the default and `PS2X_GS_HW_CLUT=serial` keeps patch 27's load.
Software is unchanged and stays the default. Change: `tools/recomp/ER-313_gs_clut_parallel.md`.

### 40.1 The rule, and how one workgroup follows it

A CLUT load reads its entries in entry order through the texture page cache (design 3.6 and 4.5), and writes no local
memory. With P0 the cached page and k the first entry whose read is on another page:
- entries before k return the cache's copy;
- entry k misses;
- every later read returns local memory as it is now, a return to P0 included;
- afterwards the cache holds the last entry's page with a copy of memory, or keeps P0 if no read missed.

`gs_clut_par.comp` (256 invocations, one entry each; a load has at most 256 entries) follows this in five steps:
1. Each invocation computes its entry's read address with the kernel's `gsk_bits` / `gsk_maskAddr`.
2. k is found with an `atomicMin` in shared memory. Entries below k read the record's copy and the others read local
   memory.
3. The new CLUT version is built in shared memory from the old slot. No two entries of one load store the same
   index, so the order of the stores does not matter.
4. After a barrier with a buffer memory barrier, the version goes to the new slot.
5. If any read missed, the workgroup copies the last entry's page into the record.

Patch 27's `gs_clut.comp` is unchanged. All 17 earlier shaders' SPIR-V is byte-identical, and the `out\neg` tree's
build of the new shader is byte-identical to the main tree's.

### 40.2 GPU safety

- **Dry run first.** A CPU-only dry run (`PS2X_GS_HW_DRYRUN`) of all 29 captures came before the first GPU run.
  Every CLUT load is one dispatch of one workgroup (2,572 over the captures). Every other dispatch line and the
  submission estimates are identical to ER-281's dry run, because the 5 ms estimate per CLUT dispatch is kept (an
  upper bound: 0.007 ms measured).
- **Bounded by the old path.** No invocation does more than one entry plus 8 page words, so a dispatch cannot take
  longer than patch 27's one-thread one.
- **One job, watchdog armed.** Every GPU run was one job at a time, with ER-281's watchdog armed
  (`work_er313\scripts\watchdog.ps1`). There was no `nvlddmkm` event during the card.

### 40.3 Counters and the named test

New GPU counters (`[er313] CLUT loads (parallel)` line) count the loads, the entry reads served from the record's
copy, how many of those differ from local memory (stale), and the loads with no miss.
- **Title capture (`er276\gs_20261128_203143_0`).** 4 loads, 512 reads from the copy, **0 stale**. That is ER-276's
  count-mode prediction, which ER-279 could not compare (38.5). End VRAM is still equal to the live run (479747a7...),
  and the presented frames are e36944ec... as before.
- **All captures (HF, default settings).** 2,572 loads, 370,688 entry reads from the record's copy, **0 stale in every
  capture**, 1,448 loads with no miss. As with texel reads (design 4.5), the game never pays for the stale lead; it
  is a correctness mechanism.

### 40.4 Start-up self-test

Part (c) (non-draw commands against Software) gains five steps, now 61:
- a T4 load that sets the record to page 100;
- an upload onto it (the record goes stale);
- a T8 CSM2 load whose 256-entry row crosses pages 100-103: 64 entries come from the stale copy, the rest from memory;
- an upload onto page 103;
- a load that starts on page 102 and comes back to the stale page 103, which must read memory.

The self-test runs whichever CLUT path is chosen and passes on both.

### 40.5 Fuzzer

`er276_gs_fuzz --hw --xfer`, with the new `--clut` on 8 of the 11 runs. `--clut` makes about 40 % of the steps CLUT
loads, most on eight CLUT pages, half of those CSM2 rows over several pages. Uploads go onto those pages, and loads
often repeat the last one's place as T4 or T8, half of those after a T4 load there and an upload onto it, in the same
step. Without the switch every seed's stream is unchanged.

All runs were Hardware against Software, except 503 (against the CPU kernel, `--akernel`). One GPU job, watchdog
armed, Wed 15:27 - 16:44:

| Seed | Arith | Switches (exact / flip / ER-143) | Mode | Steps (compared every) | Primitives | CLUT loads (dispatched) | Entry reads from the record's copy (stale) | Loads with no miss | Transfers / clears / writes | Differences |
|---|---|---|---|---|---|---|---|---|---|---|
| 501 | hf | 1 / 1 / 1 | `--clut --runs 40 --mx game` | 50,000 (25) | 23,006 | 20,031 (13,567) | 155,656 (33,101) | 2,564 | 8,335 | 0 |
| 502 | hf | 0 / 0 / 0 | `--clut --mx game` | 20,000 (1) | 9,123 | 8,002 (5,326) | 56,104 (13,803) | 929 | 3,353 | 0 |
| 503 | hf | 1 / 1 / 1 | `--clut --akernel --runs 40` | 30,000 (25) | 13,848 | 11,897 (7,886) | 86,984 (18,955) | 1,413 | 4,987 | 0 |
| 504 | hf | 0 / 1 / 0 | `--clut` | 50,000 (25) | 23,023 | 20,031 (13,236) | 148,224 (32,553) | 2,352 | 8,162 | 0 |
| 506 | hf | 1 / 1 / 1 | `--runs 40 --mx game` | 50,000 (25) | 39,088 | 3,982 (1,742) | 2,640 (0) | 25 | 5,946 | 0 |
| 507 | hf | 0 / 0 / 0 | `(plain)` | 30,000 (25) | 23,472 | 2,344 (1,042) | 1,904 (0) | 18 | 3,560 | 0 |
| 511 | sf | 1 / 1 / 1 | `--clut --runs 40 --mx game` | 30,000 (25) | 13,811 | 11,974 (7,972) | 96,304 (20,761) | 1,553 | 5,023 | 0 |
| 512 | sf | 0 / 0 / 0 | `--clut` | 20,000 (1) | 9,196 | 7,984 (5,318) | 63,000 (13,565) | 974 | 3,360 | 0 |
| 513 | sf | 1 / 1 / 1 | `--runs 40` | 30,000 (25) | 23,432 | 2,397 (1,044) | 1,152 (0) | 13 | 3,562 | 0 |
| 505 | hf | 1 / 0 / 1 | `--clut --big --spread` | 20,000 (10) | 9,138 | 8,041 (5,447) | 65,008 (14,382) | 1,067 | 3,423 | 0 |
| 514 | sf | 1 / 0 / 1 | `--clut --big` | 20,000 (10) | 9,208 | 7,960 (5,329) | 62,824 (14,228) | 1,027 | 3,320 | 0 |
| **total** | | | | **350,000** | **196,345** | **104,643 (67,909)** | **739,800 (161,348)** | **11,935** | **53,031** | **0** |

The CLUT-heavy runs give about 11 entry reads from the record's copy per dispatched load, a fifth of them stale.
That covers stale leads that leave the page and misses that come back to it. The three runs without `--clut` exercise
the rest of the renderer with the parallel loads.

### 40.6 Negative controls

Eight plants, built only into `out\neg`. Each planted shader was compiled into that tree's shader header, so the
source tree was never edited; the clean variant's header is byte-identical to the main tree's. Each plant ran the
CLUT-heavy fuzz (seed 600, `--clut --runs 40 --mx game`, 3,000 steps, compared every 5). Each also has a gated variant
that goes wrong only from CLUT slot 64 on, so it gets past the start-up self-test and shows whether the fuzzer alone
catches it.

| Plant | Plain: start-up self-test | Gated (from slot 64): fuzzer |
|---|---|---|
| none (the real shader) | 61 steps equal | PASS, 0 differences |
| N1 the lead ignored: entries before k read local memory | caught (step 45, CLUT load: state blob); the Hardware renderer refuses to start | caught at step 269 (state blob: CLUT) |
| N2 off by one: entry k read from the copy too | caught (step 39) | caught at step 269 |
| N3 page rule: every read of the record's page from the copy, also after a miss | caught (step 52) | caught at step 1,284 |
| N4 the record set from the first entry's page instead of the last | caught (step 50) | caught at step 314 (record page base 0xD0000 against 0xD6000) |

Every difference shows first in the state blob (CLUT or record), with 0 bytes of local memory different. A CLUT error
reaches pixels only when a later primitive samples it.

### 40.7 Replay matrix

`er142_gs_replay` over all 29 readable captures, in one GPU job, Wed 2 Dec 16:45 - 17:07, with no driver event
(`scripts/matrix.sh`). Software and Hardware with the HF raster and parallel CLUT loads (`hwhf`) ran in every setting:
`PS2X_GS_THREAD` 0 / 1 / check x `PS2X_SPRITE_FLIP` 1 / 0 x `PS2X_GS_EXACT_CONSTANT` 1 / 0, plus
`PS2X_GS_RASTER=0`. Two more replays per capture ran with default settings: the SF raster with parallel loads
(`hwsf`) and HF with patch 27's serial loads (`hwser`). 812 replays in all.

| Result | Count |
|---|---|
| Hardware (HF, parallel CLUT) / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Hardware (SF, parallel CLUT) / Software pairs | **29 of 29** |
| Hardware (HF, serial CLUT, patch 27's path kept) / Software pairs | **29 of 29** |
| Hardware (HF, parallel) against ER-281's matrix (HF, serial), same settings | **377 of 377** equal |
| Software against ER-281's matrix | **377 of 377** equal (Software unchanged) |
| Check-mode replays with a mismatch | 0 of 232 |
| Settings where thread modes 0 / 1 / check disagree | 0 |
| Hardware replays that fell back to Software | 0 |
| Latch mismatches against the live run | the same on both renderers, as in spikes 35-39: ER-274's latch in `gs_20261128_145024_2` (every setting), `gs_20261129_173512_0` with patch 24 off |

### 40.8 Speed

`scripts/timing.sh`, default settings (GS thread on), one replay at a time, Wed 2 Dec 19:19 - 19:21. Noita was closed
and Wallpaper Engine paused at LuciDin's word; the GPU was at 0 % before the start. Replay time excludes start-up;
GPU busy is from timestamps. The serial column is patch 27's load in the same session, so the two columns compare
directly. ER-281's column comes from another session and varies (the movies run 100-150 ms of GPU without any CLUT
load).

| Capture | Software ms | HF, serial CLUT: ms (GPU busy) | HF, parallel CLUT: ms (GPU busy) | GPU busy saved | parallel GPU / Software | ER-281 HF GPU busy | hashes |
|---|---|---|---|---|---|---|---|
| ER-141 corridor | 37 | 62 (32.2) | 37 (7.5) | 24.6 | 0.20x | 34 | equal |
| ER-141 beach | 39 | 51 (24.2) | 43 (14.8) | 9.5 | 0.37x | 26 | equal |
| Agetec movie | 351 | 308 (103.3) | 303 (103.3) | -0.1 | 0.29x | 147 | equal |
| FMV | 412 | 366 (103.8) | 369 (103.4) | 0.4 | 0.25x | 119 | equal |
| FromSoftware logo | 408 | 248 (34.3) | 247 (34.3) | -0.0 | 0.08x | 44 | equal |
| ER-270 beach 1 | 48 | 53 (19.2) | 44 (10.3) | 8.9 | 0.21x | 22 | equal |
| ER-270 beach 2 | 47 | 57 (23.3) | 48 (13.7) | 9.6 | 0.29x | 24 | equal |
| ER-270 beach (far cliff) | 42 | 33 (11.3) | 27 (5.4) | 5.8 | 0.13x | 12 | equal |
| ER-270 beach 4 | 36 | 27 (12.4) | 23 (5.9) | 6.5 | 0.16x | 13 | equal |
| ER-270 beach 5 | 38 | 38 (19.6) | 33 (11.1) | 8.6 | 0.29x | 23 | equal |
| ER-270 beach 6 | 22 | 40 (23.3) | 31 (15.3) | 8.0 | 0.68x | 26 | equal |
| title | 10 | 7 (2.5) | 6 (1.9) | 0.6 | 0.20x | 3 | equal |
| story text | 9 | 5 (0.9) | 5 (0.9) | 0.0 | 0.11x | 1 | equal |
| story picture to cutscene | 46 | 59 (33.8) | 48 (17.9) | 15.9 | 0.39x | 38 | equal |
| cutscene (ship) | 42 | 57 (36.1) | 46 (19.8) | 16.3 | 0.48x | 45 | equal |
| story picture (boat) | 9 | 10 (5.5) | 10 (5.5) | 0.0 | 0.62x | 6 | equal |
| cutscene (Cain in the boat) | 67 | 62 (36.0) | 48 (21.1) | 14.9 | 0.32x | 41 | equal |
| cutscene start | 53 | 67 (34.5) | 54 (17.9) | 16.6 | 0.34x | 40 | equal |
| cutscene (ship) 2 | 45 | 62 (36.0) | 49 (20.3) | 15.6 | 0.46x | 40 | equal |
| cutscene (boat) | 63 | 56 (34.3) | 44 (21.8) | 12.5 | 0.34x | 42 | equal |
| memory-card load | 11 | 3673 (3667.8) | 3660 (3655.1) | 12.7 | 327.11x | 4135 | equal |
| save room | 16 | 18 (9.7) | 11 (2.3) | 7.4 | 0.14x | 12 | equal |
| beach (ER-276) | 33 | 31 (18.2) | 28 (9.5) | 8.7 | 0.29x | 23 | equal |
| pause Options | 15 | 4781 (4776.6) | 4729 (4724.4) | 52.2 | 324.56x | 5281 | equal |
| ER-142 menu 0 | 32 | 34 (10.7) | 27 (3.1) | 7.6 | 0.10x | 11 | equal |
| ER-142 menu 1 | 37 | 37 (11.6) | 32 (4.0) | 7.6 | 0.11x | 17 | equal |
| ER-142 menu 2 | 22 | 4975 (4961.6) | 4913 (4899.2) | 62.4 | 223.89x | 5705 | equal |
| ER-142 menu 3 | 32 | 33 (11.5) | 25 (3.8) | 7.7 | 0.12x | 14 | equal |
| ER-142 corridor | 50 | 85 (43.1) | 57 (14.1) | 29.0 | 0.28x | 54 | equal |

Per-dispatch GPU time (`PS2X_GS_HW_TIMING`, ER-141 corridor and ER-142 corridor; each count includes the start-up
self-test's 10 loads):

| Capture | Serial: dispatches, total, mean | Parallel: dispatches, total, mean |
|---|---|---|
| ER-141 corridor | 167, 28.4 ms, 0.170 ms (worst 0.7) | 167, 1.1 ms, 0.007 ms (worst under 0.05) |
| ER-142 corridor | 189, 31.3 ms, 0.166 ms (worst 0.6) | 189, 1.2 ms, 0.007 ms (worst under 0.05) |

**What it means.**
- **GPU time.** CLUT loads are no longer a bound. Gameplay and cutscene GPU time is now 2-22 ms (serial in the same
  session: 6-43 ms). It is below Software's replay time on every gameplay and cutscene capture (0.10x to 0.68x;
  ER-281 had 20 of 23, with three at 1.03-1.07x).
- **What bounds it next.** The per-pass fixed costs (ER-305) and the raster. The movies and the logo are unchanged:
  they have no CLUT loads.
- **The three menu captures.** Memory-card load, pause Options and ER-142 menu 2 stay at 3.7-4.9 s (ER-304: one
  full-screen primitive on the one-thread path).
- **Replay time, host and GPU.** It is now below or equal to Software on 12 of the 21 gameplay and cutscene captures
  outside those menus, and up to 1.4x above on the rest (ER-270 beach 6: 31 against 22 ms). The host side is
  ER-280's.

### 40.9 Files

- Recomp: `patches/er313_gs_clut_parallel.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 31,
  `tools/recomp/ER-313_gs_clut_parallel.md`, this section.
- Patch 31's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_clut_par.comp`; changed `CMakeLists.txt`,
  `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `tools/er276_gs_fuzz.cpp`.
- Outside git: `C:\rs\recomp\work_er313\`:
  - `a\`, the files before the change (`a_sha1.txt`), and `pre\`, the tools before it;
  - `scripts\`, `logs\`, `fuzz_logs\`, `neg\` (the plants) and `neg_results.txt`;
  - results: `dry_all.txt`, `fuzz_campaign.txt`, `fuzz_table.txt`, `matrix.txt`, `matrix_agg.txt`, `timing.txt`,
    `speed_table.txt`;
  - `spv_pre\`, `pipecache.bin`, `NOTES.md`.

### 40.10 Not verified / Unconfirmed / Unofficial

- The live game in Hardware mode (ER-280); other GPUs and drivers (the start-up self-test is the guard).
- No capture has a stale CLUT entry read (0 of 370,688 reads from the record's copy). The stale-lead path is proven
  only by the self-test, the fuzzer's synthetic loads and the plants.
- Speed figures come from one machine (RTX 3050, driver 610.47) with the GPU otherwise idle; replay times vary by
  session (the serial and parallel columns are from the same session).
- Unofficial labels: `PS2X_GS_HW_CLUT`, `gs_clut_par`, `--clut`, `kClutStatWord`.

## 41. ER-280: the Hardware renderer on the GS thread in the live game, and its live proof (ER-144's build card e) (Wed 2 - Thu 3 Dec 2026)

Written by ER-280 (Opus 5.5, high). Work ran Wed 2 Dec 20:07-20:32 Eastern, then paused on LuciDin's word. It resumed
Thu 3 Dec 00:42-01:09 (the matrix), and the live runs went 03:22-03:52 (LuciDin overrode the 01:45 stop). Question
(design `docs/gs_compute_design.md` 5.4, 6.1 steps 6-8): can the Hardware renderer run on ER-141's GS thread in the
live game, still exactly Software's results, with the GPU started early instead of at the next readback, a Software
fallback on a lost device, and how fast is it live?

**Short answer: yes for every scene it can reach, and faster where the GS was the bound.**
- **Live check mode, 0 mismatches.** Four check-mode runs compared Hardware with a synchronous Software shadow at every
  presented frame and readback: SF, HF and the serial-CLUT path, from boot to the NEWGAME cutscene, plus HF gameplay
  in the cave corridor. In all, 44,397 presented frames, 55,200 memory and state compares and 10,803 readbacks.
- **Cross replays.** All 5 captures made live in Hardware replay to their live results through Software (single
  thread and threaded) and through Hardware.
- **Replay matrix, 0 differences.** 841 replays; Hardware 377 of 377 pairs equal to Software.
- **Fallback.** A forced device loss falls back to Software with its log line, live and in replays. A forced self-test
  refusal starts Software.
- **Speed, live A/B.** The cutscene's heavier part goes from 18-20 FPS (Software, GS-bound) to 30 FPS (Hardware,
  game-thread bound); the movies stay at 60 on both.
- **Not reached live in Hardware:** the memory-card load screen (CONTINUE) and pause Options. Each costs seconds per
  frame there (ER-304's one-thread path). L1 stopped at the slot list, so the save room, CONTINUE and pause Options were
  not run live; the beach and save room are covered by the matrix only.

The thirty-second local patch `er280_gs_live.patch` is an EX option inside the Hardware renderer, which stays off by
default. Software is unchanged and stays the default. Change: `tools/recomp/ER-280_gs_live.md`.

### 41.1 What changed on the GS thread

| Change | Before (patches 27-31) | Now | Why exact |
|---|---|---|---|
| When work reaches the GPU | at sync points (readbacks, latches, snapshots) and at the 300 ms estimate budget; FINISH submitted only what was recorded, with the open pass still unrecorded | early (`PS2X_GS_HW_SUBMIT=early`, the default): the open pass closes at FINISH and is submitted then, after every 2,000 primitives closed into passes, and at each presenter snapshot. `sync` keeps the old behaviour | one queue and a full barrier before every command: submission timing changes when the GPU runs, never what it reads; a pass break only splits work (design 5.1) |
| The presenter's page snapshot | recorded and waited for on the GS thread (it stalled every latch until the GPU had finished) | recorded and submitted on the GS thread into a 4 MiB presenter area (readback buffer 72 -> 76 MiB); the presenter's thread waits for that timeline value and copies the pages out | the copies sit at the same point of the stream; nothing else writes that area; an unfinished snapshot is finished before the next is recorded (the frontend never leaves one) |
| Command-buffer ring | 4 deep: the GS thread waited whenever the GPU was more than 4 submissions behind | 16 deep | only how far the host may run ahead |
| A lost device | logged, then every later call used dead GPU state | `VK_ERROR_DEVICE_LOST` (submit, wait, or `PS2X_GS_HW_FORCE_LOST`) switches every later call to a Software `GSCpuBackend` on the same local memory, with the CLUT, page cache record, transfer state and local-to-host bytes the host has; one log line says what was lost | not exact by nature: GPU writes not yet read back are gone, and the line says how many pages |

Diagnostics: `PS2X_GS_HW_FORCE_LOST=N` (the N-th submission after the start-up self-test counts as lost),
`PS2X_GS_HW_FORCE_SELFTEST_FAIL=1` (a real difference in self-test part (a)), and `PS2X_GS_HW_HOSTTIME=1` (host time
by kind, with the GPU waits, at exit). No shader changed: every SPIR-V module is patch 31's.

### 41.2 GPU safety

- **Dry run first.** A CPU-only dry run of all 29 captures in both submission modes (`dry_all.txt`) showed the same
  dispatches and the same pass counts in each mode, and the same worst submission estimates as ER-313's (up to 429 ms
  estimated, against the 2 s reset). FINISH closes no extra pass in a replay: in the captures the latch follows FINISH
  with no primitive between.
- **Watchdog and load.** Every GPU run had the watchdog armed and ran as the one GPU job. 0 `nvlddmkm` events during
  the card. Noita was closed for the live runs, at LuciDin's word.
- **L1's stall.** With the GPU at 100% for the memory-card screen there was still no driver event: the submission
  budget held under load.

### 41.3 Replay matrix (Thu 3 Dec 00:42-01:09, the final patch-32 build, one GPU job)

`er142_gs_replay` over all 29 readable captures: Software and Hardware (HF, parallel CLUT, early submission) in every
setting (`PS2X_GS_THREAD` 0 / 1 / check, sprite flip 1 / 0, exact constant 1 / 0, plus `PS2X_GS_RASTER=0`). One
default-settings replay per capture of ER-279's sync submission, the SF raster and the serial CLUT loads. 841 replays
(`matrix.txt`, `matrix_agg.txt`):

| Result | Count |
|---|---|
| Hardware (early) / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **377 of 377** |
| Hardware sync / SF / serial-CLUT against Software | **29 / 29** each |
| Check-mode replays with a mismatch | 0 of 232 |
| Settings where thread modes disagree | 0 |
| Software against ER-313's matrix | 377 of 377 equal (Software unchanged) |
| Hardware (early) against ER-313's Hardware (sync) | 377 of 377 equal |
| Latch mismatches against the live run | only ER-274's known ones, on both renderers (as spikes 35-40) |

A first attempt on Wed (170 of 841, all equal) was stopped at the pause; the result above is the full rerun.

### 41.4 Fallback

| Test | Result |
|---|---|
| `PS2X_GS_HW_FORCE_SELFTEST_FAIL=1`, replay | self-test (a): 1 difference; `renderer: software (... self-test found a difference)`; the replay equals the Software reference |
| `PS2X_GS_HW_FORCE_LOST=1`, replay | fallback before any draw (0 pages lost); the replay equals the reference exactly |
| `FORCE_LOST=10` / `40`, replay (cutscene capture) | fallback line (174 / 206 pages stale, CLUT and page cache record lost); the replay completes on Software; end VRAM differs, as expected |
| `FORCE_LOST=600`, live (run L5) | at about 10 s, during the logos: `falling back to Software from here`, 334 of 512 pages stale, CLUT kept, record lost; the game ran on in Software to the title; LuciDin: "picture looked fine" |

### 41.5 Live runs (Thu 3 Dec 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each, run tables per handoff item 7; `C:\rs\recomp\scripts\er280_run.ps1`, logs `work_er280\logs\live\`, shots `C:\rs\recomp\shots\er280_*`)

| Run | Start | Setting | Route | Result |
|---|---|---|---|---|
| L1 | 03:22 | Hardware HF, check | boot, logos, FMV, title, CONTINUE | boot to title: 1,800 frames, 1,800 compares, **0 mismatches**. LuciDin: "froze on load screen", the memory-card slot list (on Software it responds at once). The process was blocked with the GPU at 100% and no driver event; killed by PID at his word. Reading (**Unconfirmed**): ER-304. That screen's capture `er276\gs_20261129_173731_0` takes 3.7 s per replay in Hardware (one full-screen textured primitive on the one-thread path), so live it costs seconds per frame. |
| L2a | 03:25 | the same, NEWGAME route | | relaunched at LuciDin's word after about 40 s (no mismatch, no event) |
| L2 | 03:26 | Hardware HF, check, captures | boot, title, NEWGAME, cutscene about 10 min, then gameplay (the cave corridor) | **35,439 frames, 45,600 compares, 10,161 readbacks, 0 mismatches** (4 padding-only); 3 captures (cutscene x2, gameplay). LuciDin closed the window after opening pause (ER-304's Options risk) |
| L3 | 03:40 | Hardware **SF**, check | boot, title, NEWGAME, cutscene | **0 mismatches** over the run. The last progress line (1,184 frames, 1,200 compares) was printed early; the SF cutscene is slow (GPU 100%), and no mismatch line appeared up to the close at 120 s. 1 capture |
| L4 | 03:43 | Hardware HF, **serial CLUT**, check | the same | **5,974 frames, 6,600 compares, 626 readbacks, 0 mismatches**; 1 capture |
| L5 | 03:46 | Hardware HF, `FORCE_LOST=600` | boot, title | fallback (41.4) |
| A / B | 03:49 / 03:51 | Software / Hardware HF, ER-272's temporary counters | logos, FMV, NEWGAME, about 60 s of cutscene | 41.6 |

**Cross replays** (design 6.1 step 6): the 5 live Hardware captures in `E:\Claude\Project Ringsmith\captures\gs\er280\`
(`gs_20261203_032930_0`, `_033015_1`, `_033807_2` (gameplay), `_034204_0` (SF), `_034504_0` (serial)) each replay to
their live end VRAM and presented frames through Software with the GS thread off (the original path) and on, and
through Hardware (HF; also SF for the SF capture, and both CLUT paths for the serial one). 0 latch, result or readback
mismatches.

Not run live: CONTINUE, the save room, the beach and pause Options. The CONTINUE route needs the memory-card slot list,
and pause Options has the same one-thread path (4.7 s per replay); LuciDin ruled the NEWGAME route too long for
gameplay tests until ER-304 is fixed. The corridor was reached through NEWGAME (L2).

### 41.6 Speed

**Live A/B** (ER-272's temporary counters, `scripts\er280_diag.py` apply / restore; per-second lines; frames = DISPFB1
changes at VBlank; GS thread = its CPU time per second). The same short route both times; LuciDin drove:

| Scene | Software (run A) | Hardware HF, early submission (run B) |
|---|---|---|
| Agetec / FromSoftware logos, FMV | 60 FPS | 60 FPS |
| NEWGAME cutscene, first about 20 s | 27-28 FPS; GS thread 87-97% busy | 27-30 FPS; GS thread 81-92%; game thread waits 110-195 ms per second at the per-frame StoreImage drain |
| cutscene, about 22-50 s in (the heavier part ER-272 timed) | **18-20 FPS**, GS-bound (GS thread 93-100%) | **30 FPS**, steady; StoreImage wait about 2 ms per second; GS thread 56-78%; game thread about 19 ms per frame (the bound at 30 FPS) |

Reading it: Hardware removes the GS as the cutscene's bound; the game thread (EE + VU1, about 19 ms per frame) caps
it at 30. The Hardware GS thread is still 56-92% busy on the CPU, more than the replay host times suggest. Its
breakdown was not printed: closing the window skips the exit line, as with ER-271's VU1 counters. Why it is that busy
is **Unconfirmed**. Candidates are the per-primitive pass building, the driver's own CPU time in `vkWaitSemaphores`
or submissions, and the GS thread's spin before it sleeps (ER-231).

**Replays** (Wed 20:2x with Noita on the GPU, the build before the 16-deep ring, `timing_probe.txt`, 5 replays each):
early submission roughly halves the GS thread's busy time on gameplay captures (ER-141 corridor 100 -> 56 ms, ER-142
corridor 166 -> 63 ms over 5 replays). Replay ms stay about the same (40-65 ms), because in a replay the presenter now
waits for the GPU instead and no game work overlaps it. Host time per primitive is about 0.5 us for the draw (page
sets, admission, binning) plus 0.2 us of set-up. The 16-deep ring cut command-buffer waits from 78 to 9 (cutscene) and
from 1,519 to 134 (FMV) per 5 replays.

**Ready to be the default?** Not yet. It is exact everywhere it was tested: 0 differences in the matrix, 0 live
mismatches, the cross replays, the fallback. It is faster where the GS bounds the frame (the cutscene's heavier part,
19 -> 30 FPS). But three screens are unusable live in Hardware (the memory-card slot list, pause Options, ER-142 menu
2: seconds per frame). ER-304 is the blocker. After it, a gameplay A/B on the CONTINUE route (save room, corridor,
beach) should precede LuciDin's decision.

### 41.7 Files

- Recomp: `patches/er280_gs_live.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 32,
  `tools/recomp/ER-280_gs_live.md`, this section, spike 40's header (ER-313 ended 19:26, not about 20:00).
- Patch 32's files (in `game_build\ps2xRuntime`): `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`.
- Outside git: `C:\rs\recomp\work_er280\` (`a\` the files before (`a_sha1.txt`), `pre\` the exes before,
  `er280_build_2027\` the Wed build, `scripts\` (build, watchdog, watchdog_ev for L5, dry_all, timing, matrix, agg,
  make_patch, er280_diag), `logs\` (`live\` the runs' logs, `cross\`, `dry\`), `forced\`, `dry_all.txt`,
  `timing_probe.txt`, `matrix.txt`, `matrix_agg.txt`, `matrix_partial_2032.txt`, `PAUSE.md`);
  `C:\rs\recomp\scripts\er280_run.ps1`; captures `E:\Claude\Project Ringsmith\captures\gs\er280\`.
- `game_build`: patch 32 applied, the game exe rebuilt at 03:52 with Software default and no counters.

### 41.8 Not verified / Unconfirmed / Unofficial

- Live in Hardware: CONTINUE, the save room, the beach and pause Options (ER-304), and gameplay A/B speed.
- Why L1 stalled: the ER-304 reading above is Unconfirmed (not traced live).
- L3's check count after its last progress line: no mismatch line was printed, but no total either (the window was
  closed).
- Why the Hardware GS thread is still 56-92% busy live (41.6).
- A real device loss (only forced ones were tested; a real one needs a GPU reset).
- Other GPUs and drivers (the start-up self-test is the guard).
- Unofficial labels: `PS2X_GS_HW_SUBMIT`, early / sync submission, `PS2X_GS_HW_FORCE_LOST`,
  `PS2X_GS_HW_FORCE_SELFTEST_FAIL`, `PS2X_GS_HW_HOSTTIME`, presenter area, FINISH pass close.

## 42. ER-304: Z pages only when Z is used: the menus' full-screen sprite off the one-thread path (ER-279 follow-up 2) (Thu 3 Dec 2026)

Written by ER-304 (Opus 5.5, medium), Thu 3 Dec 2026, 04:06-06:16 Eastern (unattended; no live run). Question: three
menu captures (the memory-card slot list after CONTINUE, pause Options, ER-142 menu 2) took 3.5-4.8 s per replay in
Hardware, and live the slot list stalled (ER-280's run L1, spike 41.5). Which page set refuses their full-screen
textured primitive, and can the page sets be made exact so that it takes the tile path, with Software's results bit for
bit?

**Short answer: its Z pages, which it never touches; yes.**
- **Cause.** On all three captures the refused primitive is a 640 x 224 sprite whose texture (TBP 4480, CT32, TBW 10,
  bilinear) is the area of its own Z buffer (ZBP 4480, Z32). It has ZTE = 1 with ZTST = ALWAYS and ZMSK = 1, so the
  kernel reads and writes no Z byte. But the page sets counted the Z rectangle whenever ZTE was set, so its 70 texture
  pages met its 70 Z pages ("feedback") and ER-278's per-primitive path drew it on one GPU thread.
- **Fix.** The thirty-third local patch `er304_gs_zpages.patch` (inside the Hardware renderer, which stays off by
  default): a primitive's Z pages count only when Z is read (ZTST GEQUAL / GREATER) or written (ZTE with ZMSK 0).
  `PS2X_GS_HW_ZPAGES=zte` keeps the old rule. No shader changes. Software is unchanged and the default.
- **Proofs.** Replay matrix 986 replays, **442 of 442** Hardware / Software pairs equal; fuzzer 370,000 steps, 0
  differences, 10,126 tile primitives drawn with their texture on their unused Z area; three negative controls
  caught.
- **Speed.** Memory-card load **3,508 -> 20 ms** per replay (174x), pause Options **4,542 -> 81 ms** (56x), ER-142 menu
  2 **4,726 -> 53 ms** (89x). Still 1.9x, 5.8x and 2.4x Software's time: the passes' fixed costs, not the raster
  (42.6).

Change: `tools/recomp/ER-304_gs_zpages.md`.

### 42.1 Which page set (PASSLOG plus a detail line)

`PS2X_GS_HW_PASSLOG=1` now prints an `[er304] refused:` line for each primitive the pass path refuses: the check, the
registers, the page counts. CPU-only dry runs (`PS2X_GS_HW_DRYRUN`) of the three captures, patch 32's rule:

| Capture | Check | Primitive | Frame | Z | Texture | Pages f / z / t; t & (f or z) |
|---|---|---|---|---|---|---|
| `er276\gs_20261129_173731_0` (memory-card load) | texture meets written | sprite, box 0..639 x 0..223 | CT32, FBP 0, FBW 10 | ZTE 1, ZTST 1 (ALWAYS), ZMSK 1, Z32, ZBP 4480 | CT32, TBP 4480, TBW 10, 1024 x 256, STQ, bilinear, REPEAT | 70 / 70 / 70; 70 |
| `er276\gs_20261129_173814_3` (pause Options) | the same | the same | the same | the same | the same | the same |
| `gs_20261123_171551_2` (ER-142 menu 2) | the same | the same | CT32, FBP 2240, FBW 10 | the same | the same | the same |

The frame and Z pages are apart (frame pages 0-69 or 70-139, Z 140-209). The texture is the Z area. ER-276's exact count
had already found no real feedback (spike 38.10). The rule `gsk_pixel` follows (`gs_exact_kernel.h`, the per-pixel
function the reference, the tile raster and the per-primitive path share):

| Z access | When |
|---|---|
| read | ZTE 1 and ZTST GEQUAL or GREATER (with ZTE 0, `ztest` is ALWAYS) |
| written | ZTE 1, ZMSK 0 and the alpha test keeps the Z write |
| neither | ZTST ALWAYS (or ZTE 0) with ZMSK 1 |

Z bytes are not read through the texture page cache. Patch 29's pass key already took the Z buffer only "when Z is read
or written" (the same `zUsed`). Only the page sets still used ZTE alone.

### 42.2 The change

In `submitTile` (the pass admission) the Z rectangle's pages (and its page span, for the pass's 4 MiB alias rule) are
taken only when `zUsed`. Then a primitive with Z unused has no Z pages: pixel ownership, feedback, RAW / WAR and the
pass-level alias checks meet only the bytes it touches. A pass cannot mix primitives with Z used and unused (their pass
keys differ). ER-278's per-primitive path (`recordDraw`: lines, points and refused primitives) keeps ZTE's rule; it is
conservative, and nothing in the captures needs it. Counters: `[er304] tile primitives with ZTE set and Z unused (no Z
pages counted): N, of them with texture pages on their Z area M`.

Dry runs of all 34 captures (CPU only, `dry_all.txt`, before the first GPU run): only the three menu captures change
host decisions. Their per-primitive draw is gone ("ordered primitive" breaks 1 -> 0, the same passes otherwise), and
submissions go 123-136 -> 11-24 and dispatches 865-1,851 -> 305-1,291. Every other capture is as in ER-280's dry run.
In those three captures every tile primitive has ZTE set with Z unused (58, 199 and 238), and exactly one per capture
reads its Z area. No other capture has a tile primitive with Z unused.

### 42.3 GPU safety

One GPU job at a time; the watchdog (`work_er304\scripts\watchdog.ps1`) armed from 04:14 for every GPU run; 0
`nvlddmkm` events and 0 `VK_ERROR_DEVICE_LOST` in any log. The dry runs sized the new work first: the menu captures'
worst raster dispatch estimate 7.6 ms and worst submission estimate 303-305 ms, within the existing rules (a submission is sent once its estimate passes 300 ms; every other capture's worst stays at
up to 429 ms, as in spikes 40-41). The first GPU run was one replay of the memory-card capture (equal to Software, 24.6 ms).

### 42.4 Replay matrix (04:17-04:42, the final build, one GPU job)

`er142_gs_replay` over all 34 readable captures (ER-280's five live captures added): Software and Hardware (HF,
parallel CLUT, early submission) in every setting (`PS2X_GS_THREAD` 0 / 1 / check x sprite flip 1 / 0 x exact constant
1 / 0, plus `PS2X_GS_RASTER=0`), and per capture one default-settings replay of the sync submission, the SF raster and
the serial CLUT loads. 986 replays (`matrix.txt`, `matrix_agg.txt`):

| Result | Count |
|---|---|
| Hardware / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **442 of 442** |
| Hardware sync / SF / serial CLUT against Software | **34 / 34** each |
| Check-mode replays with a mismatch | 0 of 272 |
| Settings where thread modes disagree | 0 |
| Software against ER-280's matrix (its 29 captures) | 377 of 377 equal (Software unchanged) |
| Hardware against ER-280's Hardware | 377 of 377 equal |
| Latch mismatches against the live run | only ER-274's known ones (`gs_20261128_145024_2`, `gs_20261129_173512_0` with patch 24 off), on both renderers |

`PS2X_GS_HW_ZPAGES=zte` on the three menu captures: the old per-primitive path (3.5-4.7 s), equal to Software.

### 42.5 Fuzzer and negative controls

New fuzzer mode `--zread`. Half of the primitives take their texture from their own Z buffer (TBP = ZBP, half of
those with TBW = FBW), and 70% of those have Z unused (ZTE 1, ZTST ALWAYS, ZMSK 1: the menus' sprite). Of the other
half, 20% put their frame on their own Z buffer with Z only read (ZTST GEQUAL / GREATER, ZMSK 1): a frame / Z alias that
must still be refused. Campaign, one GPU job (05:02-06:12, `fuzz_campaign.txt`, `fuzz_table_raw.txt`):

| Seed | Arith | Switches (exact / flip / ER-143) | Mode | Steps (compared every) | Primitives | Tile primitives with Z unused (texture on their Z area) | Differences |
|---|---|---|---|---|---|---|---|
| 601 | hf | 1 / 1 / 1 | `--zread --runs 40` | 50,000 (25) | 38,952 | 4,163 (1,857) | 0 |
| 602 | hf | 0 / 0 / 0 | `--zread` | 20,000 (1) | 15,569 | 1,645 (740) | 0 |
| 603 | hf | 1 / 1 / 1 | `--zread --runs 40 --mx game` | 50,000 (25) | 39,002 | 3,991 (1,865) | 0 |
| 604 | hf | 1 / 0 / 1 | `--zread --runs 200` | 30,000 (50) | 23,337 | 2,495 (1,147) | 0 |
| 605 | hf | 1 / 1 / 1 | `--zread --akernel --runs 40` | 30,000 (25) | 23,416 | 2,649 (1,243) | 0 |
| 606 | hf | 0 / 1 / 0 | `--zread --clut --runs 40` | 30,000 (25) | 13,830 | 1,415 (680) | 0 |
| 607 | hf | 1 / 1 / 1 | `--runs 40` | 30,000 (25) | 23,494 | 219 (0) | 0 |
| 608 | hf | 0 / 0 / 0 | (plain) | 30,000 (25) | 23,276 | 252 (20) | 0 |
| 609 | hf | 1 / 0 / 1 | `--zread --runs 40 --big` | 20,000 (10) | 15,538 | 1,429 (629) | 0 |
| 611 | sf | 1 / 1 / 1 | `--zread --runs 40` | 30,000 (25) | 23,334 | 2,516 (1,201) | 0 |
| 612 | sf | 0 / 0 / 0 | `--zread` | 20,000 (1) | 15,628 | 1,644 (744) | 0 |
| 613 | sf | 1 / 1 / 1 | `--runs 40` | 30,000 (25) | 23,263 | 204 (0) | 0 |
| **total** | | | | **370,000** | **278,639** | **22,622 (10,126)** | **0** |

(All runs `--hw --xfer`: 39,415 CLUT loads, 7,343 TEXFLUSH and 46,020 transfers / clears / writes in all.)

**Negative controls** (`game_build\out\neg`; plants switched by `PS2X_ER304_PLANT`, which existed only there; the source
was restored afterwards and checked by SHA-1, 7b234444; `neg_results.txt`). Seed 710, 5,000 steps, compared every step:

| Plant | `--zread` | `--zread --runs 40` |
|---|---|---|
| none (the real rule) | 0 differences | 0 differences |
| Z pages never counted | caught, step 798 (7 local-memory bytes) | caught, step 675 (the record) |
| Z pages only for a Z read (Z writes missed) | caught, step 1,540 | caught, step 1,612 |
| Z pages only for a Z write (Z reads missed) | not caught | caught, step 1,206 (4 local-memory bytes) |

The third plant needs a frame on Z pages that are only read. Before the frame / Z alias case was added to `--zread`
it passed 70,000 steps (seeds 700-702; `neg_results.txt`), so that case is what makes the fuzzer see it.

### 42.6 Speed

`scripts/timing.sh`, default settings (GS thread on), one replay at a time, 06:12-06:14, GPU otherwise near idle;
GPU busy from timestamps (`timing.txt`, `speed_table.txt`). Every Hardware replay ended with Software's end VRAM and
frames digest, on all 34 captures.

| Capture | Software ms | Hardware ms (ER-280, spike 41 / ER-313) | Hardware ms (ER-304) | GPU busy ms | ER-304 / Software |
|---|---|---|---|---|---|
| memory-card load | 10.5 | 3,508 (with `PS2X_GS_HW_ZPAGES=zte` today) | **20.1** | 15.6 | 1.9x |
| pause Options | 14.1 | 4,542 | **81.4** | 76.3 | 5.8x |
| ER-142 menu 2 | 21.9 | 4,726 | **53.3** | 41.1 | 2.4x |

Elsewhere the host decisions did not change: on the gameplay, cutscene and movie captures Hardware takes 0.61-1.49x
Software's replay time in this run. The three menus are no longer the outliers by hundreds of times. They now run at about 12-50 frames
per second if a capture is one frame of work (it is by default, spike 19). Their GPU time is many small passes, not
raster: 46, 173 and 203 passes (most closed by uploads, "transfer", and by "cache order"), worst raster dispatch
estimate 7.6 ms, about 0.2-0.45 ms of GPU per pass. That is the per-pass fixed cost ER-305 measures (reading:
**Unconfirmed**, not timed per pass here). Pause Options at 81 ms per frame would still feel slow live; ER-315's live
run will show it.

### 42.7 Files

- Recomp: `patches/er304_gs_zpages.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 33,
  `tools/recomp/ER-304_gs_zpages.md`, this section, a line in `docs/gs_compute_design.md` 5.3.
- Patch 33's files (in `game_build\ps2xRuntime`): `src/lib/gs/gpu/gs_gpu_backend.cpp`, `tools/er276_gs_fuzz.cpp`.
- Outside git: `C:\rs\recomp\work_er304\` (`a\` the files before (`a_sha1.txt`), `pre\` the exes before, `scripts\`
  (build, build_neg, watchdog, dry_all, matrix, agg, timing, fuzz_campaign, make_patch, plant, edit scripts), `logs\`
  (`dry\` the dry runs, matrix and timing run logs, the watchdog's output), `neg\` (the plant runs, the clean source
  and its SHA-1), `dry_all.txt`, `dry_counters.txt`, `matrix.txt`, `matrix_agg.txt`, `matrix_partial_stopped.txt` (a
  first matrix stopped at 52 lines to add the counters), `fuzz_jobs.txt`, `fuzz_campaign.txt`, `fuzz_logs\`,
  `neg_results.txt`, `timing*.txt`, `speed_table.txt`, `er304_gs_zpages.patch`); `game_build\out\neg\` the
  negative-control build.
- `game_build`: patch 33 applied; the replay tool and fuzzer rebuilt; the game exe rebuilt with Software default.

### 42.8 Not verified / Unconfirmed / Unofficial

- Live in Hardware: the memory-card slot list, CONTINUE, the save room and pause Options (LuciDin holds live runs for
  him; the CONTINUE-route live check and gameplay A/B are ER-315's). That L1's live stall was this primitive is now
  very likely but **Unconfirmed** live.
- Why the menu captures' remaining GPU time is per-pass cost (42.6): **Unconfirmed** (not timed per pass).
- ER-278's per-primitive path still counts Z pages whenever ZTE is set (conservative, unchanged).
- Other GPUs and drivers (the start-up self-test is the guard).
- Unofficial labels: `PS2X_GS_HW_ZPAGES`, `--zread`, `PS2X_ER304_PLANT` (negative-control tree only), the
  `[er304]` lines.

## 43. ER-305: the Hardware renderer's per-pass costs and gameplay's extra passes (ER-279 follow-up 3) (Thu 3 Dec 2026)

Written by ER-305 (Opus 5.5, high), Thu 3 Dec 2026, 04:12-08:26 Eastern (reading and design 04:12-06:18 while ER-304
held the build slot; build and GPU work from 06:18; no live run). Question (handoff ER-305, spikes 39.8 and 40.8): with
the hardware-float raster and parallel CLUT loads, what does each pass of the tile raster cost on the GPU (barriers,
blob copy, record kernels, raster), and can the per-pass fixed costs and the number of passes on gameplay come down,
with Software's results bit for bit?

**Short answer: yes. Gameplay and cutscene GPU time is down 26% in all, and passes are down 68%. The fixed per-pass
commands were never the main cost: they were 15% of gameplay GPU time, and the raster is 70%.**
- **Measured per command.** A new diagnostic (`PS2X_GS_HW_CMDPROF`) timestamps every command in the normal stream.
  Over 25 gameplay, cutscene and in-game menu captures, the fixed per-pass commands came to 13 us per pass plus the
  blob copy. The blob copy is bandwidth: 512 bytes per primitive record.
- **Fewer passes, two causes, two exact changes.** (1) The host now keeps the page cache record's **stale set**: the
  pages it could be stale on. Stale-record checks drop from 18-94 per gameplay or cutscene capture to 0, and
  cache-order breaks drop from 17-74 to 1. (2) **Hardware-float passes may hold 256 primitive boxes on a block**
  (soft-float passes keep 128). The estimate for that is measured, the soft-float defer keeps its bound, and no
  submission carries much more than 300 ms.
- **Results.** 25 captures: GPU busy **324.3 -> 239.7 ms** (-26%), passes **1,785 -> 570**, commands 16,087 -> 5,551.
  The cutscenes go from 17-22 to 11.6-16.4 ms per capture. The worst submission estimate falls from 429.5 to 305.0 ms.
- **Proofs.** Replay matrix 1,020 replays: **442 of 442** Hardware / Software pairs equal; patch 33's tracking, sync,
  SF and serial CLUT 34 / 34 each. Fuzzer 526,000 steps, 0 differences (with a new `--stack` mode, blocks up to 201
  boxes and 9.4 M pixel-primitive pairs redrawn in soft float after a deferral). Three negative controls caught.
- **Settles spike 42.6's open reading.** The three menu captures and the movies are bound by uploads, not passes:
  161 of pause Options' 224 uploads take ER-277's one-invocation ordered path (70 of its 77 ms).

The thirty-fourth local patch `er305_gs_pass_costs.patch` is an EX option inside the Hardware renderer, which stays off
by default. Inside it the changes are the default; `PS2X_GS_HW_RECSET=old` keeps the old record tracking. No shader
changes. Software is unchanged and stays the default. Change: `tools/recomp/ER-305_gs_pass_costs.md`.

### 43.1 Per-command profile (`PS2X_GS_HW_CMDPROF`)

`PS2X_GS_HW_TIMING` (patch 28) runs each dispatch alone, so it cannot see barrier waits, copies or fills in the real
stream. The new diagnostic writes a timestamp (bottom of pipe) after every command of the normal pipelined stream, in a
query pool of its own. A command's time is the gap from the previous command's end to its own end, which includes its
barrier wait. The gaps are summed per kind and printed at exit. Results cannot change: only timestamps are added, and
a command buffer whose 2,048 timestamp slots run out is submitted at once. Before the change, these were the commands
of one hardware-float pass: the blob copy, two fills (last-read and lead keys), `gs_pass_aux` mode 0 and `gs_lead` (on
a stale-check pass), a fill of the defer counter, the HF tile dispatch, the `gs_tile_defer` indirect dispatch, and
`gs_pass_aux` mode 1, each behind a full barrier.

**The per-pass cost table** (`cost_table.txt`). GPU ms summed over the 25 gameplay / cutscene / in-game menu captures
(every capture except the movies, the logo, the title and story screens, and the three upload-bound menus), one replay
each, default settings, the GPU otherwise idle:

| Kind | Before (patch 33) | Stale set and keys (S1 + F1) | After (patch 34) |
|---|---|---|---|
| passes / commands | 1,785 / 16,087 | 1,144 / 8,421 | **570 / 5,551** |
| GPU busy (sum of the kinds) | 324.3 ms | 278.5 ms | **239.7 ms** |
| raster (HF tile dispatches) | 228.2 ms | 199.3 | 166.6 |
| `gs_tile_defer` (indirect; 0 deferred pixels in the captures) | 4.1 ms (2.3 us per pass) | 2.8 | 1.3 |
| `gs_lead` | 3.3 ms (892 dispatches) | 0 | 0 |
| `gs_pass_aux` (modes 0 and 1) | 10.0 ms (2,677) | 4.6 | 2.4 |
| blob copy into the pass buffer | 25.9 ms (14.5 us per pass) | 24.5 | 22.9 (40.1 us per pass) |
| fills (keys, defer counter) | 6.2 ms (4,462) | 1.9 | 1.1 |
| CLUT loads | 9.2 ms | 8.6 | 8.6 |
| uploads / other transfers / readbacks | 37.1 ms | 36.5 | 36.5 |
| **fixed per pass** (copy, fills, aux, lead, defer) | 49.4 ms, 27.7 us per pass | 33.8 ms | **27.6 ms** |
| the same without the copy | 23.6 ms, 13.2 us per pass | 9.3 ms | **4.8 ms**, 8.4 us per pass |

**What it shows.**
- The fixed commands cost about 13 us per pass, plus the blob copy at about 0.8 us per primitive.
- The raster is 70% of gameplay GPU time. It shrank too (-27%): fewer, fuller dispatches.
- The blob copy scales with primitives, not passes (22.9 ms after). It is the largest fixed item left.

The movies and the logo spend their time in uploads (95 of 107 ms) and readbacks. The three menu captures do too (43.6).

### 43.2 The record's stale set (S1)

**Before.** The host tracked the page cache record (design 4.5) with a growing set of pages it may be on (every
texture and CLUT page read since the last TEXFLUSH) and one "fresh" flag, cleared by any write to any of them. Gameplay
seldom flushes, so after the first texture upload into a page read earlier, every textured primitive was a lead
candidate: ER-280's dry run checked 94 of 121 passes in a cutscene capture. And every CLUT load inside such a pass
closed it ("cache order", 17-74 per capture), because the load runs before the pass's raster.

**Now.** `m_recStale` holds the pages the record can be on while stale:
- a write adds the written pages that are in the possible set;
- a CLUT load sets the possible set to its own pages and keeps in the stale set only those of them it already held;
- TEXFLUSH and reset empty both; LoadCaptureState makes both "all", then one page (stale only if its copy differs);
- a primitive or CLUT load may meet a stale record only if its pages meet the stale set.

`PS2X_GS_HW_RECSET=old` keeps the old test (A / B; its dry runs give patch 33's passes exactly).

**Why it is exact.**
- In the reference, a read returns the cache's copy C0 only before the first miss, and only on the cached page P0.
  C0 differs from memory only if P0 was written after the copy was taken. The stale set collects exactly those writes.
- A CLUT load reads every one of its entries (16 or 256; the CLD skip and invalid CPSM return before the event).
  Afterwards the record is on the last entry's page (if any read missed) or still on P0. In the second case P0 is the
  page of every entry, so it is among the load's pages, and it is stale only if it was stale before.
- So a primitive whose pages miss the stale set reads no stale byte, and its pass needs no stale lead.
- **A CLUT load recorded inside a pass** (it runs on the GPU before the pass's raster, with the record the pass found)
  gives the reference's entries and record whenever its pages miss the stale set. Proof by induction over the earlier
  CLUT loads recorded inside the same pass: on the GPU the record is either the one the previous pass left, which is
  the reference's at that point, or one left by an earlier load in this pass. A missing load leaves a fresh copy, whose
  page the pass then neither writes (WAR, transfer rules) nor lets go stale; a load that does not miss keeps the record
  only when all its entries are on its page, which keeps that page in the stale set. So whenever the GPU's record is
  stale, its page is in the host's stale set at the load. Then a load whose pages miss the stale set reads memory
  everywhere the reference does. The record it leaves equals the reference's: the last entry's page with a copy of
  memory, or a fresh page kept.

**Dry runs** (`dry_s1.txt`): gameplay and cutscene stale-check passes 18-94 -> 0, cache-order breaks 17-74 -> 1,
cutscene passes 107-131 -> 50-85. The title capture keeps its 7 stale-check passes and its 64 real stale reads (the
lead is still needed there). The logo keeps its 280. Pause Options and ER-142 menu 2 keep 31 and 140 cache-order breaks:
TEXFLUSH after a textured primitive, which the stale set does not change.

### 43.3 The block bound for hardware-float passes (P2)

ER-279's bound of 128 primitive boxes on any 8 x 8 block of a pass was sized for the soft-float pixel: 1.0 ms per
primitive-pixel per invocation, 128 ms. With the HF raster, `PS2X_GS_HW_TIMING` measured the worst HF tile dispatch at
0.9 ms with 128 boxes, on five gameplay / cutscene captures (`logs/timing1`). That is about 0.007 ms per
primitive-pixel. But `gs_tile_defer` redraws a deferred pixel in soft float from its deferred primitive to the end of
its list, so the soft-float bound still holds there. Dry runs at higher caps (`dry_cap*.txt`, CPU only;
`PS2X_GS_HW_BLOCKCAP` now goes up to 4,096 in a dry run) gave cutscene passes of 50-85 at 128, 20-43 at 256, 15-27 at
512 and 12-18 at 1,024. But under the soft-float estimate the worst submission estimate rose to 561 / 804 / 1,267 ms.

**Rule (patch 34).**
- A pass whose primitives are drawn in hardware float may hold `kBlockCapHf` = 256 boxes on a block. Soft-float passes
  keep 128.
- The HF tile dispatch is estimated at `kPixMsHf` = 0.1 ms per primitive-pixel: over 10x the measured worst. Its
  throughput term is 0.005 ms per lane.
- The `gs_tile_defer` dispatch keeps the soft-float bound (1.0 ms x boxes). Its tiles' throughput share is held to
  300 ms minus that bound (at least 20 ms), so one dispatch stays within the submission budget.
- `VkHost::reserve` submits the recorded work first when a dispatch would carry the pending estimate past 300 ms. This
  changes when work runs, never what or in which order.

The cap is a work bound, not a correctness rule: a pass break only splits work (design 5.1).

**Dry run** (`dry_p2.txt`):
- cutscene passes 107-131 -> 20-43, gameplay beaches -46% to -65%;
- worst submission estimate **429.5 -> 305.0 ms**, every capture;
- worst single-dispatch estimate 280 ms (the soft-float defer bound), about 7x under the 2 s reset.

**Measured on the GPU** (`logs/timing2`, captures at cap 256): worst HF tile dispatch 1.4 ms (estimate 25.6 ms or more),
and `gs_tile_defer` empty (0 deferred pixels in every capture). The fuzzer's deep-list mode (43.5): worst `gs_tile_defer`
**50.8 ms against 201.9 ms estimated**, with 201 boxes on a block and every fourth primitive deferred.

### 43.4 Not built (measured, not worth it)

- **CLUT loads inside stale-check passes** (the card's Unconfirmed idea). Inside a pass only the pre-pass copy C0 can
  ever be served stale, and only before the pass's first miss, counting primitive reads and CLUT entry reads together.
  So one stale lead per pass would do, with queued CLUT loads as members, the record kept in place until `gs_pass_aux`
  mode 1, and a pending page. Designed in `C:\rs\recomp\work_er305\NOTES.md` (P1). After S1, gameplay has 1 cache-order
  break per capture, so it was not built.
- **The defer counter in the pass buffer** (one fill less per raster dispatch): all fills together are 1.1 ms over the
  25 captures after S1 / F1.
- **Fewer barriers** (dependency tracking in VkHost): not attempted.

### 43.5 Fuzzer and negative controls

New fuzzer mode `--stack N` (runs of 1..N triangles and sprites with one held target):
- a tiny scissor (8-24 pixels a side), so blocks get deep lists;
- one Z test and one MXCSR for the whole run, with a quarter of the primitives FTZ / DAZ, so they are drawn in soft
  float after the HF pass;
- tile-path formats, a frame width of at least 2, textures of at most 64 x 64 from the shared slots;
- transfers, CLUT loads and TEXFLUSH rare inside a run; compare rarely (`--every` 500-1,000) so the passes stay long.

Without `--stack`, every seed's stream is unchanged. A CPU-only dry run sized it before its first GPU run (`logs/dry`).

| Campaign | Runs | Steps | Primitives | CLUT loads (entry reads from the record's copy, stale) | TEXFLUSH | Transfers / clears / writes | Differences |
|---|---|---|---|---|---|---|---|
| ER-313's shape (seeds 701-714: hf and sf, `--clut`, `--runs 40 / 200`, `--akernel`, `--big --spread`, one with `PS2X_GS_HW_RECSET=old`), 06:40-07:51 | 13 | 420,000 | 244,104 | 116,723 (828,016, 181,594) | 8,495 | 62,922 | **0** |
| `--stack` (seeds 720 timed, 721-725: hf, one sf, one with `--clut`, one with `--runs 40`), 08:16-08:20 | 6 | 106,000 | 104,367 | 837 | 105 | 740 | **0** |
| **total** | 19 | **526,000** | **348,471** | | | | **0** |

In the `--stack` runs, blocks reached 140-201 boxes in HF passes (the SF run broke at 128, as it should). 9,446,422
pixel-primitive pairs were redrawn in soft float after a deferral (seeds 721-725). The ER-313-shape runs never built a
block over 7 boxes, which is why `--stack` was added. All runs were `--hw --xfer`, Hardware against Software (seed 703: `--akernel`,
against the CPU kernel), one GPU job, the watchdog armed.

**Negative controls** (`game_build\out\neg`; plants switched by `PS2X_ER305_PLANT`, which existed only there; the
source was restored afterwards and checked by SHA-1, efe42098; `neg_results.txt`). The gated variants switch on only
after the start-up self-test, to show what else catches them. Title capture `er276\gs_20261128_203143_0` (64 real stale
reads); fuzz seed 600 `--clut --runs 40 --mx game`, 3,000 steps, compared every 5:

| Plant | Start-up self-test | Title capture (gated) | Fuzz (gated) |
|---|---|---|---|
| none | passes | = live (479747a7...), 64 reads from the copy, 64 stale | 0 differences |
| N1 the stale set's write rule dropped | **refuses** (Hardware does not start) | **caught**: 76009622..., 0 reads from the copy | **caught**, step 2,509 (CLUT state) |
| N2 a CLUT load empties the stale set | passes | not caught | **caught**, step 2,509 |
| N3 the lead keys zeroed (F1) | **refuses** | **caught**: 76009622... | not caught in 3,000 steps |

### 43.6 Replay matrix (07:51-08:15, the patch-34 build, one GPU job)

`er142_gs_replay` over all 34 readable captures:
- Software and Hardware (HF, parallel CLUT, early submission, the stale set, cap 256) in every setting
  (`PS2X_GS_THREAD` 0 / 1 / check x sprite flip 1 / 0 x exact constant 1 / 0, plus `PS2X_GS_RASTER=0`);
- per capture, one default-settings replay of each of: patch 33's record tracking (`hwold`), the sync submission, the
  SF raster and the serial CLUT loads.

1,020 replays (`matrix.txt`, `matrix_agg.txt`):

| Result | Count |
|---|---|
| Hardware / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **442 of 442** |
| Hardware with `PS2X_GS_HW_RECSET=old` / sync / SF / serial CLUT against Software | **34 / 34** each |
| Check-mode replays with a mismatch | 0 of 272 |
| Settings where thread modes disagree | 0 |
| Software against ER-304's matrix | 442 of 442 equal (Software unchanged) |
| Hardware against ER-304's Hardware | 442 of 442 equal |
| Latch mismatches against the live run | only ER-274's known ones (`gs_20261128_145024_2`, `gs_20261129_173512_0` with patch 24 off), on both renderers |

Besides the matrix: every profile replay in this card ended with the before build's end VRAM, and every timing replay
with Software's (34 captures each run).

### 43.7 Speed

`scripts/timing.sh`: default settings (GS thread on), 3 replays each, 06:33-06:36, the GPU otherwise idle (0% before).
Before = ER-304's shipped exe (`pre\`), after = patch 34 (with patch 33's tracking as a third column). GPU busy and
passes are per replay; every column ended with Software's end VRAM and frames digest on all 34 captures
(`speed_table.txt`).

| Capture | Software ms | Before: Hardware ms (GPU busy), passes | After: Hardware ms (GPU busy), passes | GPU busy after / before |
|---|---|---|---|---|
| ER-141 corridor | 36.1 | 34.5 (7.5), 32 | 33.1 (6.5), 16 | 0.87 |
| ER-141 beach | 38.9 | 39.7 (14.8), 91 | 38.0 (10.8), 34 | 0.73 |
| ER-270 beach 1 | 45.1 | 38.8 (10.1), 51 | 37.1 (7.5), 19 | 0.74 |
| ER-270 beach 2 | 45.7 | 43.4 (13.8), 83 | 42.7 (10.1), 30 | 0.73 |
| ER-270 beach 5 | 35.9 | 27.3 (10.9), 62 | 26.6 (7.9), 23 | 0.73 |
| ER-270 beach 6 | 20.5 | 27.8 (15.4), 103 | 26.4 (13.9), 47 | 0.90 |
| story picture to cutscene | 45.2 | 42.3 (18.0), 111 | 39.6 (13.4), 28 | 0.74 |
| cutscene (ship) | 39.5 | 37.7 (19.7), 121 | 37.2 (15.0), 32 | 0.76 |
| cutscene (Cain in the boat) | 65.1 | 41.9 (20.6), 116 | 38.3 (11.6), 23 | 0.56 |
| cutscene start | 49.9 | 46.1 (17.2), 107 | 46.3 (12.7), 25 | 0.74 |
| cutscene (boat) | 61.6 | 38.8 (21.6), 131 | 36.6 (15.4), 41 | 0.71 |
| ER-280 cutscene 1 | 70.8 | 48.0 (19.6), 115 | 46.4 (12.4), 28 | 0.63 |
| ER-280 cutscene 2 | 51.6 | 41.4 (21.3), 113 | 38.3 (11.8), 20 | 0.56 |
| beach (ER-276) | 31.5 | 21.9 (9.5), 49 | 21.3 (6.6), 17 | 0.70 |
| ER-142 corridor | 48.5 | 51.7 (14.1), 41 | 53.0 (13.1), 26 | 0.93 |
| pause Options | 12.9 | 81.3 (77.1), 173 | 81.1 (76.9), 173 | 1.00 |
| Agetec movie | 341.1 | 303.7 (107.8), 40 | 306.7 (108.0), 40 | 1.00 |

**What it means.**
- **GPU time** is down 10-44% on every gameplay and cutscene capture. It is now 0.10-0.68x Software's replay time on
  the 25 gameplay / cutscene / in-game menu captures (before 0.10-0.75x).
- **Replay time** (host and GPU) barely moves (-5% to +2%). A replay is bound by the GS thread's host work, which is
  ER-316's: ER-280 measured about 0.7 us per primitive of host time, and a replay does not overlap game work.
- **Live**, the effect should show where the GPU was the bound (the cutscene's heavier part, spike 41.6), but the game
  thread caps that at 30 FPS. Not run live (LuciDin holds live runs).
- **Still unchanged:** the movies, the logo and the three menus. Their time is uploads (43.8).

### 43.8 What bounds the Hardware renderer now

| Where | Bound | Reading |
|---|---|---|
| gameplay / cutscene GPU | the HF raster (167 of 240 ms over the 25 captures) | the next GPU lever; ER-281 noted 128 registers and two workgroups per SM (not tuned) |
| per-pass fixed | the blob copy, 22.9 ms over the 25 captures (512-byte records; draw states not deduplicated, design 5.2's proposal) | Unconfirmed: dedup would roughly halve it |
| menus (memory-card load 15.7 ms, pause Options 77 ms, ER-142 menu 2 41 ms GPU) | uploads: 161 of pause Options' 224 uploads take ER-277's ordered path (one invocation per command: the rectangle is not pixel-disjoint) | settles spike 42.6's Unconfirmed per-pass reading |
| movies (108-110 ms GPU for 40 frames) | uploads (22,520 upload dispatches, 95 ms) | the same path |
| replay time | the GS thread's host work | ER-316 |

### 43.9 GPU safety

- **Dry runs first.** A CPU-only dry run of all 34 captures came before each new build's first GPU run (before, S1,
  caps 256-1,024, P2), and one of `--stack` before its first. The estimates are in 43.3.
- **One GPU job at a time.** No `nvlddmkm` event during the card; no `VK_ERROR_DEVICE_LOST` in any log.
- **The watchdog was not running for the first GPU work (06:21-06:24).** The first launch exited at once (its `-Since`
  argument). The smoke run and the two full profile runs, about 70 replays and one job at a time, ran without it. Found
  at 06:24 and checked: 0 driver events since midnight, 0 lost devices in the logs. Relaunched with a plain date string,
  proven to fire by a planted log line (06:25:56), re-armed 06:26:09, and checked alive before every GPU job after that.
- **Measured against the estimates:** worst HF tile dispatch 1.4 ms (estimated at least 25.6); worst `gs_tile_defer`
  50.8 ms (estimated 201.9).

### 43.10 Files

- Recomp: `patches/er305_gs_pass_costs.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 34,
  `tools/recomp/ER-305_gs_pass_costs.md`, this section, a line in `docs/gs_compute_design.md` 4.5.
- Patch 34's files (in `game_build\ps2xRuntime`): `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`,
  `tools/er276_gs_fuzz.cpp`.
- Outside git, in `C:\rs\recomp\work_er305\`:
  - `a\` the files before (`a_sha1.txt`), `pre\` the exes before, `ref\` and `draft\` (the design-time copies);
  - `scripts\`: build, build_neg, watchdog, dry_all, prof, profsum, costtable, passes, timing, speed_table, matrix,
    agg, fuzz_campaign, chain, plant, make_patch, edit_p2, edit_fuzz 1-4;
  - `logs\` (`dry\`, `prof\`, `timing1\`, `timing2\`, `neg\`, the run logs, the watchdog's output), `fuzz_logs\`;
  - results: `dry_*.txt`, `prof_*.txt`, `cost_table.txt`, `timing_*.txt`, `speed_table.txt`, `matrix.txt`,
    `matrix_agg.txt`, `fuzz_campaign*.txt`, `fuzz_table_raw.txt`, `neg_results.txt`;
  - `er305_gs_pass_costs.patch`, `NOTES.md`.
- `game_build`: patch 34 applied; the replay tool, fuzzer and game exe rebuilt (08:20; Software the default).

### 43.11 Not verified / Unconfirmed / Unofficial

- **Live in Hardware** (LuciDin holds live runs; ER-315).
- **Fuzz coverage at the exact cap.** No fuzz run reached exactly 256 boxes on a block (the most was 201); the captures
  reach 256 and are equal in the matrix.
- **The fuzzer misses one plant on its own.** N3 (zeroed lead keys) is caught only by the self-test and the title
  capture, not by 3,000 fuzz steps.
- **Estimates.** The HF estimate (0.1 ms per primitive-pixel) and the defer bound are measured on one GPU (RTX 3050,
  driver 610.47) with the GPU otherwise idle.
- **The per-command profile** attributes barrier waits to the command after them. Its kinds sum to within 3.2% (median 1.0%)
  of the GPU busy figure of a separate timing run.
- **Unofficial labels:** `PS2X_GS_HW_RECSET`, `PS2X_GS_HW_BLOCKCAP_HF`, `PS2X_GS_HW_CMDPROF`, stale set, `--stack`,
  `PS2X_ER305_PLANT` (negative-control tree only), `VkHost::reserve`, the `[er305]` lines.

## 44. ER-315: the Hardware renderer live on the CONTINUE route, and the gameplay A/B (ER-280 follow-up 2) (Thu 3 Dec 2026)

Written by ER-315 (Opus 5.5, medium), Thu 3 Dec 2026, 09:23-11:10 Eastern; LuciDin drove every live run (10:19-11:06).
Question (handoff ER-315, spike 41.6): with patches 33 and 34 (the menus' full-screen sprite off the one-thread path,
fewer passes), does the Hardware renderer stay exact live over CONTINUE (the memory-card slot list), the save room, the
cave corridor, the beach and pause Options, which ER-280 could not reach, and how fast is it there against Software?
This card is the last proof before LuciDin decides whether Hardware becomes the default. No renderer code changed.

**Short answer: exact everywhere, much faster in 3D, but every 2D menu is slow live.**
- **Replay matrix on patch 34, 0 differences:** 1,020 replays, 442 of 442 Hardware / Software pairs equal; old
  tracking, sync, SF and serial CLUT 34 / 34 each; 0 of 272 check-mode mismatches; all equal to ER-305's matrix.
- **Live check mode, 0 mismatches** over CONTINUE, the slot list, the save room, pause Options, the corridor with a
  camera turn and the beach (7,200 compares). The two live captures (slot list, pause Options) replay to their live
  results through Software and Hardware.
- **Gameplay is much faster in Hardware** (Software -> Hardware FPS): corridor 39 -> 55, beach 33 -> 45, red room
  54 -> 59, **combat 25 -> 51**; the NEWGAME cutscene 18.9 -> 25.7 over its first 230 s (parts hold 30).
- **Every 2D menu is slow in Hardware live:** the memory-card slot list **60 -> 13 FPS**, the pause menus (status,
  equipment, rings) 60 -> 24, pause Options 19. LuciDin: both the slot list and pause Options were "very slow" (about a
  second or more per press). The game thread then waits about 0.6-0.8 s per second for the GS thread, which itself
  uses only 30-70 ms of CPU per second: it waits on the GPU. Reading (**Unconfirmed**, not profiled live): spike
  43.6's upload-bound menus (161 of pause Options' 224 uploads take ER-277's one-invocation ordered path).

**Ready to be the default? Not yet,** on speed alone: exact everywhere tested, and it removes the GS as the bound in
3D gameplay and combat, but the memory-card screen and every pause menu would drop from 60 to 11-30 FPS. A card that
makes the menus' uploads fast (the ordered upload path) should come first; then a short live A/B of the menus.

### 44.1 GPU safety

One GPU job at a time: the matrix (09:28-09:55), the cross replays, then the live runs one by one. Watchdog
(`work_er315\scripts\watchdog.ps1`, ER-305's with ER-315's paths) proven at 09:27:49 by a planted `DEVICE_LOST` line
(it fired and stopped), re-armed 09:28:02 (PID 42900), checked alive before every GPU job and stopped at 11:07.
0 `nvlddmkm` events today, 0 `DEVICE_LOST` in any log, no Software fallback in any live run.

### 44.2 Replay matrix (09:28-09:55, patch 34 as built at 08:17-08:20)

ER-305's `matrix.sh` / `agg.py` (paths changed) over all 34 readable captures (`matrix.txt`, `matrix_agg.txt`):

| Result | Count |
|---|---|
| Hardware (HF, parallel CLUT, early submission) / Software pairs, same end-VRAM SHA-256 and presented-frames digest | **442 of 442** |
| Old record tracking / sync submission / SF raster / serial CLUT against Software | **34 / 34** each |
| Check-mode replays with a mismatch | 0 of 272 |
| Settings where thread modes disagree | 0 |
| Software and Hardware against ER-305's matrix | 442 / 442 each |
| Latch mismatches against the live run | ER-274's known set only, on both renderers, the same lines as ER-305's |

### 44.3 Live runs (Thu 3 Dec 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`; LuciDin's yes for each; `C:\rs\recomp\scripts\er315_run.ps1`, logs `work_er315\logs\live\`, shots `C:\rs\recomp\shots\er315_*`)

| Run | Start | Setting | Route | Result |
|---|---|---|---|---|
| L1 | 10:19 | Hardware HF, check mode, F9 captures | boot, CONTINUE, slot list, save 2 (Lv 59, Waterfall Cavern), save room, status menu, pause Options (Walk effect toggled), corridor, beach | **7,200 compares, 0 mismatches** (3 padding-only state differences, not counted); 2 captures; closed by LuciDin at 250 s. LuciDin: the slot list and Options "very slow" (check mode adds a synchronous Software shadow; A1 / B1 below measure without it) |
| A1 | 10:27 | Software, ER-272's temporary counters | CONTINUE, slot list, save 2, save room, corridor, beach, ring menu, second cave, red room, combat | 44.4 |
| B1 | 10:35 | Hardware HF, counters | the same, but save 3 (Lv 73) and the beach at night; pause Options opened | 44.4 |
| A2 | 10:41 | Software, counters | logos, FMV, attract loop | **ER-288 recurred**: LuciDin, "the game still freezes after playing the second FMV-Logo loop" (the table had not told him to press START on the first pass). Killed by PID at 10:45 at his word; log `er315_A2freeze_stderr.txt`. Not chased (ER-288) |
| A2b | 10:45 | Software, counters | logos, FMV, title, NEWGAME, cutscene about 7 min | 44.5 |
| B2 | 10:55 | Hardware HF, counters | | LuciDin got distracted and the attract loop ran on; killed at his word at 11:01 (log kept) |
| B2b | 11:01 | Hardware HF, counters | logos, FMV skipped, NEWGAME, cutscene about 230 s | 44.5 |

**Cross replays** (`cross_L1.txt`, `scripts\cross.sh`): `E:\Claude\Project Ringsmith\captures\gs\er315\`
`gs_20261203_102141_0` (the slot list) and `gs_20261203_102214_1` (pause Options) replay to their live end VRAM
(`= live`) and the same presented frames through Software with the GS thread off and on, and through Hardware; 0
latch, result and local-to-host mismatches. Replay ms: slot list 22-26 Software, 92 Hardware; pause Options 32-34
Software, 101 Hardware.

### 44.4 Speed: CONTINUE route (A1 / B1)

ER-272's temporary counters (`work_er315\scripts\er315_diag.py` apply / restore; one line per second; frames = DISPFB1
changes at VBlank; thread figures = CPU ms per second). Scene windows from the screenshots every 2 s
(`A1_sheet*.png`, `B1_sheet.png`); averages by `scripts\ab.py` (`ab_A1.txt`, `ab_B1.txt`):

| Scene | Software FPS (A1) | Hardware FPS (B1) | Software game / GS thread ms/s | Hardware game / GS thread ms/s; game thread's wait for the GS thread (lag) |
|---|---|---|---|---|
| memory-card slot list | **60** | **13.3** (11-20) | 87 / 653 | 16 / 31; lag 791 ms/s |
| pause menus (status, equipment, rings) | 60 (ring menu) | **23.5** (11-40) | 98 / 635 | 33 / 66; lag 626 |
| pause Options | not opened | **19.1** (11-27) | | 26 / 53; lag 697 |
| save room | 59.6 | 51.2 (4 s only) | 246 / 722 | 328 / 113 |
| cave corridor | 38.9 | **55.2** | 497 / 769; StoreImage wait 205 | 635 / 338; StoreImage wait 6 |
| beach | 33.1 | **45.1** | 486 / 730 | 652 / 326 |
| second cave | 60 | 60 | 446 / 770 | 417 / 333 |
| red room | 53.9 | **59.4** | 406 / 942 | 379 / 312 |
| combat (red room) | **25.4** (8-60), GS-bound (GS thread 991 ms/s, lag 465) | **51.3** (32-60) | 354 / 991 | 667 / 688 |

Reading it:
- In 3D the Software GS thread is 73-99% busy and the game thread waits on it (StoreImage drains in the corridor and
  beach, the ring's lag limit in combat). Hardware takes that away: the GS thread drops to 31-69% and the game thread
  (EE + VU1) becomes the bound; combat doubles.
- In the 2D menus Software runs at 60 with both threads mostly idle, while Hardware's GS thread uses almost no CPU and
  the game thread spends most of each second waiting for it (the 8-VBlank lag limit). So the GS thread is waiting for
  the GPU. ER-305 measured these screens in replay as upload-bound (spike 43.6); live, the menus redraw every frame, so
  the upload cost recurs per frame. Why exactly is **Unconfirmed** here (no live profile was taken).
- B1 loaded save 3 (Lv 73) where A1 loaded save 2 (Lv 59), and B1's beach was at night: the same areas, not identical
  scenes. The menu gap (60 against 11-30) is far larger than that difference.

### 44.5 Speed: the NEWGAME cutscene (A2b / B2b)

Windows from the cutscene's first frame (A2b t = 149 s, B2b t = 39 s; B2b skipped the FMV); `ab_A2b.txt`, `ab_B2b.txt`:

| Window | Software FPS (A2b) | Hardware FPS (B2b) | Software game / GS ms/s, StoreImage wait | Hardware game / GS ms/s, StoreImage wait |
|---|---|---|---|---|
| logos, FMV, title | 59.9 | 59.0 | 875 / 313 | 586 / 59 |
| cutscene 0-60 s | 18.5 | **26.5** | 432 / 932, 401 | 697 / 801, 37 |
| cutscene 60-180 s | 17.1 | **26.5** | 460 / 938, 383 | 682 / 603, 13 |
| cutscene 180-230 s | 23.6 | 23.0 | 546 / 841, 239 | 504 / 527, 21 |
| **cutscene 0-230 s** | **18.9** | **25.7** | 471 / 916, 357 | 647 / 638, 21 |
| (A2b only) cutscene 0-417 s | 20.6 | | 506 / 907, 307 | |

Hardware holds 30 FPS in parts (as ER-280's B run). Two stretches of B2b (about 170-190 s and 210-230 s into the
cutscene) dip to 16-20 FPS with neither thread full (game about 45%, GS about 50%, little StoreImage wait): most likely
the GPU is the bound there (**Unconfirmed**). ER-280's numbers (patch 32, a 60 s route) were 18-20 -> 30 FPS in the
heavier part.

### 44.6 Files

- Recomp: this section; `tools/recomp/ER-315_live_ab.md` (the scripts and how to rerun the A/B).
- Outside git, `C:\rs\recomp\work_er315\`: `scripts\` (watchdog, matrix, agg, cross, er315_diag, ab, sheet, build),
  `logs\` (`live\` the runs' logs and the scripts' output, `cross\`, `matrix_runs.log`, the builds, the watchdog's
  output), `matrix.txt`, `matrix_agg.txt`, `cross_L1.txt`, `ab_*.txt`, the contact sheets, `pre\` (the exes before,
  `sha1.txt`), `pre_diag\` (the four sources before the counters, `pre_diag_sha1.txt`), `pipecache.bin`, `NOTES_run.txt`;
  `C:\rs\recomp\scripts\er315_run.ps1`; captures `E:\Claude\Project Ringsmith\captures\gs\er315\`.
- `game_build`: patch 34 as shipped. The counters were applied for A1-B2b and removed (sources SHA-1 equal to before);
  all targets rebuilt at 11:06 with Software the default (the game exe differs from the 08:20 one in 9 bytes, the link
  stamp; the replay tool and the fuzzer were not relinked, SHA-1 unchanged).

### 44.7 Not verified / Unconfirmed / Unofficial

- **Why the menus are slow live** in Hardware: the upload-bound reading (spike 43.6) is Unconfirmed live; no live GPU
  profile was taken (no renderer code in this card).
- **Pause Options on Software** was not timed in A1 (not opened); ER-304's replays have it at 14 ms (Software).
- **A1 / B1 are not identical routes** (save 2 against save 3, beach by day against night); the cutscene windows are
  aligned by the cutscene's first frame, by eye from the counters and screenshots.
- **L1's last seconds**: closing the window skips the exit line; the last progress line (7,200 compares, 0 mismatches)
  was about 10 s before the close, and no mismatch line was printed.
- **B2b's dips** (GPU-bound reading) are Unconfirmed.
- **ER-288** recurred once (A2); not chased.
- **Unofficial labels:** the scene names, `[ER272D]` counter fields (ER-272's temporary counters), "lag wait".

## 45. ER-323: uploads the rectangle rule cannot prove run in parallel: the menus at 60 FPS in Hardware (ER-305 follow-up 1) (Thu 3 Dec 2026)

Written by ER-323 (Opus 5.5, high), Thu 3 Dec 2026, 11:16-19:07 Eastern; LuciDin drove every live run (12:10-16:05).
Question (handoff ER-323, spikes 43.8 and 44.4): live, every 2D menu drops in Hardware (memory-card slot list 60 -> 13
FPS, pause menus 11-40, pause Options 19). Is it ER-277's ordered upload path, as ER-305's replays suggested, and can
those uploads run in parallel with Software's results bit for bit?

**Short answer: yes, and yes. With the change the slot list, the pause menus and Options run at 60 FPS in Hardware,
as in Software; the matrix, the fuzzer and a live check pass show 0 differences.**
- **Cause confirmed live** (run R1, a per-second GPU profile): in those menus the GPU is 99.6-99.8% busy, of which
  1.6-1.8 s in every 2 s is the one-invocation ordered upload path, and the GS thread waits on the GPU for about 1.9 s
  in every 2.
- **Why the uploads took that path.** They are T8 images with buffer width 1. The rectangle rule (pixel x / page width
  below the buffer's pages per row) cannot hold there, since pages per row is 64 / 128 = 0. Yet none of their pixels
  share a byte.
- **The change: the slot walk.** For such an upload the host computes each pixel's slot with the shared kernel's own
  addressing, walking backwards; a pixel whose slot a later pixel of the same call writes is skipped, and the rest run
  one per invocation. A slot keeps its last write, so the result is the reference's. In the game no pixel is ever
  skipped; the self-test and the fuzzer exercise the skipping.
- **Speed.** Replay GPU per frame: pause Options 78.4 -> 7.6 ms, the live slot-list capture 72.3 -> 9.3, ER-142 menu 2
  42.0 -> 8.9. Live: slot list 14 -> 60 FPS, pause menus 22 -> 60, Options 18 -> 60 (Software 54-60). Status Detail
  reaches 50-53 against Software's 60; its GPU time is the HF raster and the CLUT loads, not uploads.

The thirty-fifth local patch `er323_gs_upload_walk.patch` is an EX option inside the Hardware renderer, which stays
off by default; inside it the walk is the default and `PS2X_GS_HW_UPLOAD=ordered` keeps patch 27's ordered path.
Software is unchanged and stays the default. Change: `tools/recomp/ER-323_gs_upload_walk.md`.

### 45.1 The live profile (`PS2X_GS_HW_CMDPROF_EVERY`, new)

ER-305's command profile prints only at exit, and a live run ends with a kill. The new diagnostic prints a window
every N seconds of wall time from the command buffers already finished (no wait): GPU busy, its share of the window,
the GS thread's time blocked on the GPU, GPU ms per kind, and the backend's counters. The profile now counts uploads by
the ordered path and by the walk as kinds of their own. Script `work_er323\scripts\timeline.py` puts each window beside
ER-272's per-second counters (temporary, applied for these runs and removed after).

### 45.2 Live runs (Thu 3 Dec 2026; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`, save 2; LuciDin's yes for each; `C:\rs\recomp\scripts\er323_run.ps1`, logs `work_er323\logs\live\`, shots `C:\rs\recomp\shots\er323_*`)

| Run | Start | Setting | Route | Result |
|---|---|---|---|---|
| R1 | 12:10 | Hardware HF, `PS2X_GS_HW_UPLOAD=ordered` (patch 34's uploads), profile every 2 s, counters | CONTINUE, slot list, save 2, pause menus, Options | the table below |
| R2 | 12:15 | Hardware HF with the walk, profile every 2 s, counters | the same, plus Status Detail | the table below |
| R3 | 12:18 | Software, counters | the same | the table below |
| R4 | 15:53 | Hardware HF walk, check mode | logos, FMV, attract loop | never reached the menus (the attract loop played on, then black); 19,800 compares, 0 mismatches |
| R4b | 15:59 | the same | | **froze on the first FMV** (screenshots identical from about 86 s, about 1.2 cores busy, the check went on comparing presented frames at 0 mismatches); killed by PID 16:02:23. LuciDin: fix the FMV bugs next (DISP-09: ER-335). Not chased |
| R4c | 16:03 | the same | FMV skipped, CONTINUE, slot list, save 2, corridor, Items, rings, Status Detail, Sound Settings, Options | **5,400 compares, 412 returned values, 0 mismatches** |

Scene windows from the screenshots (counter seconds; FPS = DISPFB1 changes at VBlank; GPU and wait from the profile):

| Scene | R1 Hardware, ordered uploads: FPS (range), GPU busy, ordered uploads per 2 s, GS thread's wait per 2 s | R2 Hardware, walk: FPS, GPU busy, wait per 2 s | R3 Software FPS |
|---|---|---|---|
| memory-card slot list | **14.1** (10-47), 99.8%, 1,794 ms, 1,924 ms | **60.0**, 58.0%, 7 ms | 54-60 |
| pause menus (status, equipment, rings) | **22.1** (11-35), 99.6%, 1,614 ms, 1,896 ms | **60.0**, 53.8%, 11 ms | 60 |
| Status Detail | (not separated) | **56.8** (50-60), 97.0%, 1,471 ms: HF raster about 575 ms and CLUT loads about 425 ms per 2 s | 60 |
| pause Options | **18.1** (10-31), 99.7%, 1,722 ms, 1,911 ms | **60.0**, 50.0%, 11 ms | 60 |
| movies (logos, FMV) | 60, 20-27% (uploads proven by the rectangle rule) | 60 | 60 |

R3's slot list ran at 54-60 with its GS thread 73-88% busy (ER-315's A1 had 60). The first profile window of each run
shows a nonsense wait figure (an unsigned wrap: its start reading came from another thread; Unconfirmed); the windows
after it are not affected.

### 45.3 The change (patch 35)

- `uploadWalk` (gs_gpu_backend.cpp), only for an upload call the rectangle rule cannot prove. For pixel indices
  copied + pixels - 1 down to copied: the coordinates gs_upload.comp writes the pixel at (a wide format's first pixel at
  the transfer state's x / y, every other at its index's); slot = `gsk_maskAddr(psm, gsk_bits(...)) << 1` plus 1 for
  an odd nibble; a bitmap of the 8 M slots (1 MiB, cleared after each walk from the list of slots it set); a slot
  already set means a later pixel overwrites this one, so its mask bit is set.
- `uploadRun` path 2: one pixel per invocation; when any pixel is skipped, the run's slice of the mask is staged in the
  same reservation as the run's bytes (a staging-ring wrap waits for every recorded command, so a run's inputs stay
  put until it has run). `gs_upload.comp`: `maskOff`, `masked`; for the 4-bit formats each nibble of a byte has its
  own bit.
- Start-up self-test part (c): four more uploads (CT32 and CT16 wider than their width-1 buffer, T4 taller than its
  page rows, T4HL at an odd block base), in pieces. With the earlier aliasing uploads: 22 uploads, 9 walked, 3 of them
  with skipped pixels (8,792 pixels).
- Counters (`[er323] uploads` at exit, `[er323] self-test uploads`), `PS2X_GS_HW_UPLOADLOG`, the profile kinds and
  windows (45.1).

**Why it is exact.** All pixels of one call have one format; in it every write changes exactly one slot (a word, the
low three bytes of a word, an aligned half word, a byte, a nibble; T8H / T4HL / T4HH a fixed byte / nibble of a word),
and two slots are equal or share no bit. The walk uses the addressing the shader writes with, so equal slots mean the
same bits. The reference writes in index order, so a slot ends with its last writer's value; the walk keeps exactly
that writer, the kept pixels have distinct slots, every write changes only its own bits (atomic AND / OR), and
nothing reads local memory inside the command (a full barrier before and after).

**What the captures need.** Every walked upload in the 36 captures (`PS2X_GS_HW_UPLOADLOG`) is T8 (psm 0x13) with
DBW 1: 16 x 24 and 32 x 32 images in the memory-card capture, up to 202 per menu frame; 0 skipped pixels anywhere.

### 45.4 GPU safety

- **Dry runs first** (CPU only) of all 36 captures, walk and ordered (`dry_walk.txt`, `dry_ordered.txt`): worst
  submission estimate at most 305.0 ms on every capture; the ordered dry runs equal ER-305's `dry_p2.txt`. A walked
  upload is one ordinary parallel dispatch (estimated 5 ms, measured 4.3 us mean).
- **One GPU job at a time**: the menu replays, the live runs one by one, the matrix, the fuzzer, the negative
  controls, the timings. Watchdog (`work_er323\scripts\watchdog.ps1`) proven by a planted `DEVICE_LOST` line at
  11:34:03 (it fired and stopped), re-armed 11:34:12 (PID 44568), checked alive before every GPU job, stopped
  19:02:54 without firing. 0 `nvlddmkm` events today, 0 `DEVICE_LOST` in any log, no Software fallback.

### 45.5 Replay matrix (16:06-16:40, the final build, one GPU job)

ER-305's `matrix.sh` / `agg.py` over all 36 readable captures (ER-315's two live captures are new), plus one
default-settings replay per capture with `PS2X_GS_HW_UPLOAD=ordered` ("hwup"): 1,116 replays (`matrix.txt`,
`matrix_agg.txt`):

| Result | Count |
|---|---|
| Hardware (HF, walk) / Software pairs, same end-VRAM SHA-256 and presented-frames digest | **468 of 468** |
| Ordered uploads / old record tracking / sync submission / SF raster / serial CLUT against Software | **36 / 36** each |
| Check-mode replays with a mismatch | 0 of 288 |
| Settings where thread modes disagree | 0 |
| Software and Hardware against ER-315's matrix | 442 / 442 each |
| Latch mismatches against the live run | ER-274's known set only, on every renderer |

Besides the matrix: the six walked-upload captures (`menus1.txt`) give the same end VRAM and frames in Software,
Hardware with the walk and Hardware with the ordered path, and so does every timing replay (45.8).

### 45.6 Fuzzer

`er276_gs_fuzz --hw --xfer` (`fuzz_campaign.txt`, `fuzz_jobs.txt`; ER-305's campaign shape). The fuzzer's uploads
(buffer widths 0-10, rectangles up to 90 x 50, 300 x 200 with `--big`, at x up to 200) often overrun their buffer, so
it exercises the skipping:

| Runs | Steps | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Uploads: rule / walked (pixels) / with skipped pixels (pixels skipped) / ordered | Differences |
|---|---|---|---|---|---|---|---|
| HF and SF; `--clut`, `--runs 40 / 200`, `--big`, `--spread`, `--mx game`; two with `PS2X_GS_HW_CLUT=serial`, one with `PS2X_GS_HW_UPLOAD=ordered` (seeds 801-810, 16:41-18:54) | **290,000** | 162,640 | 87,153 | 5,733 | 43,877 | 15,513 / 7,512 (15.9 M) / **469 (1,500,763)** / 1,047 | **0** |

### 45.7 Negative controls

`game_build\out\neg` (plants switched by `PS2X_ER323_PLANT`, which exists only there; the source restored right after,
SHA-1 70342668 checked; `neg_results.txt`). Gated = switched on only after the start-up self-test. Fuzz seed 820
`--big`, 3,000 steps, compared every 5; replay of pause Options (`gs_20261129_173814_3`):

| Plant | Start-up self-test | Fuzz (gated) | Pause Options replay (gated) |
|---|---|---|---|
| none | passes | 0 differences (79 walked uploads, 15 with skipped pixels) | = Software |
| P1 the skip mask dropped (overwritten pixels written too, in parallel) | **refuses** at step 8 (Hardware does not start) | **caught**, step 244 (129 bytes) | not caught (it skips no pixel) |
| P2 the walk keeps the first writer instead of the last | **refuses** | **caught**, step 79 (5,125 bytes) | not caught (it skips no pixel) |

### 45.8 Speed

`scripts/timing.sh`, default settings (GS thread on), 3 replays each, 19:01-19:02, the GPU otherwise idle. Replay ms =
median; GPU = busy time per replay (the run's total / 3). Every column ended with Software's end VRAM and frames
(`timing.txt`).

| Capture | Software ms | Hardware, ordered uploads: ms (GPU) | Hardware, walk: ms (GPU) |
|---|---|---|---|
| pause Options (ER-276) | 12.9 | 82.2 (78.4) | **11.4 (7.6)** |
| slot list (ER-315 live) | 18.4 | 83.2 (72.3) | **19.9 (9.3)** |
| pause Options (ER-315 live) | 27.2 | 98.5 (79.2) | **27.2 (8.2)** |
| ER-142 menu 2 | 20.5 | 53.6 (42.0) | **20.3 (8.9)** |
| ER-142 `171619_4` | 48.2 | 52.6 (13.2) | 47.2 (7.6) |
| memory-card load (ER-276) | 9.8 | 20.2 (16.0) | **6.9 (2.7)** |
| Agetec movie / FMV / FromSoftware logo | 339 / 407 / 395 | 306 / 377 / 243 (108 / 110 / 34) | 304 / 377 / 243 (108 / 110 / 34) |

The movies and the logo are unchanged: their uploads were already proven by the rectangle rule, and their GPU time is
22,400 upload dispatches at about 4 us each (a full barrier per command; 60 FPS live).

### 45.9 What bounds the Hardware renderer now

| Where | Bound | Reading |
|---|---|---|
| 2D menus | none at 60 FPS; Status Detail 50-60 FPS, GPU 97% (HF raster about 575 ms, CLUT loads about 425 ms per 2 s) | ER-324 (the HF raster), and the CLUT loads' share there (Unconfirmed which dominates per frame) |
| gameplay / cutscenes | the HF raster (spike 43.8), the cutscene dips (ER-332) | unchanged by this card |
| movies | per-upload dispatch cost (about 4 us each) | fine live (60 FPS) |

### 45.10 Files

- Recomp: `patches/er323_gs_upload_walk.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 35,
  `tools/recomp/ER-323_gs_upload_walk.md`, this section, a paragraph in `docs/gs_compute_design.md` 3.3.
- Patch 35's files (in `game_build\ps2xRuntime`): `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`,
  `shaders/gs/gs_upload.comp`.
- Outside git, `C:\rs\recomp\work_er323\`: `a\` (the files before, `a_sha1.txt`), `pre\` (the exes before),
  `scripts\` (build, build_game, build_neg, watchdog, dry_all, menus, matrix, agg, fuzz_campaign, timing, timeline,
  er323_diag, plant, neg, make_patch, ab, sheet), `logs\` (`live\`, `dry\`, `menus\`, `neg\`, the matrix and timing
  logs, builds, the watchdog's output), `fuzz_logs\`, results (`dry_walk.txt`, `dry_ordered.txt`, `menus1.txt`,
  `matrix.txt`, `matrix_agg.txt`, `fuzz_campaign.txt`, `neg_results.txt`, `timing.txt`, `R*_timeline.txt`,
  contact sheets), `pre_diag\`, `neg\`, `NOTES.md`, `NOTES_run.txt`; `C:\rs\recomp\scripts\er323_run.ps1`.
- `game_build`: patch 35 applied; ER-272's counters were applied for R1-R4c and removed (sources SHA-1 equal to
  before); all targets rebuilt at 19:03 (Software the default, no counters).

### 45.11 Not verified / Unconfirmed / Unofficial

- **No live F9 capture** in this card (R4c's presses were missed); ER-315's live slot-list and Options captures are in
  the matrix.
- **The skipping path in the game**: no capture skips a pixel; it is proven by the self-test, the fuzzer (469 uploads)
  and the two plants.
- **R4b's FMV freeze** (and R4's attract loop) are not chased here (ER-335, ER-288).
- **Status Detail's split** between the raster and the CLUT loads per frame is Unconfirmed.
- **Measured on one GPU** (RTX 3050, driver 610.47), the GPU otherwise idle in the replays; the live runs had the
  desktop beside them.
- **Unofficial labels:** `PS2X_GS_HW_UPLOAD`, `PS2X_GS_HW_UPLOADLOG`, `PS2X_GS_HW_CMDPROF_EVERY`, slot walk, the
  `[er323]` lines, `PS2X_ER323_PLANT` (negative-control tree only), the scene names.

## 46. ER-335: the movie freezes (FMV skip, attract loop, opening FMV) (Thu 3 - Fri 4 Dec 2026)

Written by ER-335 (Opus 5.5, high), Thu 3 Dec 2026 20:29 to Fri 4 Dec 2026 about 10:50 Eastern (the session stood idle from
about 20:50 to 03:24 and from 04:50 to 09:54, waiting for LuciDin; he asked to go on past 2 AM; he drove L1-L4). Question (handoff ER-335, with ER-136, ER-288, ER-059):
why does the port freeze in the movies, as shipped, and can it be fixed as on PCSX2?

LuciDin's answers before any tracing (global rule): he has seen the freeze after Start in the opening FMV (ER-136)
and in the attract loop's movies (ER-288); the last frame stays on screen; on PCSX2 / console the FMV plays, then the
title, and Start skips straight to the title.

**Short answer: one cause behind all of them, in the HLE movie path, plus three runtime faults it exposed; fixed
as shipped in the thirty-sixth local patch `er335_mpeg_ipu_ring.patch` (six parts, each with its switch).**
- **The cause.** Eternal Ring's movie player feeds the video bitstream into its own 256 KiB ring (videoDec+0x48 =
  `0x0034D0B0`), which on the console the IPU's input DMA (channel 4) empties as it decodes; the player frees the
  sectors the DMA has read only in libmpeg's **Nodata** callback (type 1, `func_001C8CA8` -> `func_001C79D8`, by the
  channel's MADR). The port's HLE libmpeg never called Nodata and the runtime never ran channel 4, so the ring never
  drained: it filled within the first second of every movie and stayed full. At the end of the input the main thread
  writes the 4-byte end code into that ring (`func_001C8A30`) and retries, yielding, until it fits; with the ring full
  it never fits, the decoder finishes on its own, and the main thread loops for ever with the playing flag set: the
  last frame stays on screen. The skip after Start goes through the same write (ER-136), and so does the end of every
  attract-loop movie (ER-288) and of the opening FMV (R4b, Unconfirmed: no dump).
- **Why it was intermittent, and worse with every movie.** The video callback copies a packet only if it fits
  (all or nothing), so a full ring keeps a leftover of 0 to one packet; the end code fits while that leftover is 4 or
  more. Two HLE faults pushed the count past the ring's size (R5 260,628 > 258,048 in C1): the demux ran its stream
  callbacks as queued asynchronous invocations that start on whichever thread next reaches the dispatcher, so two
  could pass the free-space check before either added its bytes; and the HLE kept every movie's six callback
  registrations, so movie n ran n Background callbacks per picture (reading, Unconfirmed: this is why the as-shipped
  runs froze at the fifth movie, the attract loop's second Agetec movie, in both D1 and C1).
- **The fix (patch 36).** (1) HLE `sceMpegGetPicture` calls the Nodata callbacks (before Background) while the video
  stream still has data to come; (2) a to-IPU DMA completes at once as a sink (the HLE decodes from its own copy), its
  registers left as the DMAC leaves them, with D_STAT CIS4 and the DMAC interrupt; (3) the demux runs its stream
  callbacks synchronously, in order, on the calling thread, chained at one invocation depth; (4) HLE `sceMpegCreate`
  clears the struct's callbacks; (5) no time slicing between EE threads of equal priority, as the PS2 kernel; (6) a
  deleted thread's invocation stacks are reused. Parts 1-2 drain the ring; 3-4 stop the overshoot; 5 keeps the
  player's end order (decoder state 2, then 3 with the queue drained, then playing flag 0, as ER-018's PCSX2 log);
  4 and 6 stop the 1 MiB callback-stack area running out (upstream: about 10 movies; with part 1 alone: 8).
- **Proof.** Hands-off runs with the fix: 13 movie endings in 10 minutes (F8: the opening FMV and six attract cycles),
  every one through 2 then 3, 0 stalls; as shipped, D1 and C1 froze at the fifth movie. Skip trials (auto Start):
  10 of 10 clean (B1-B10, Start at 18-77 s: decoder state 1, then 3 with the queue drained, then playing flag 0; as shipped, batch A was also 10 of 10, the skip freeze being rare). Live (LuciDin drove): four runs, no freeze (L1 a Start skip, CONTINUE, gameplay and pause menus; L2 the FMV to its end and one attract cycle; L3 the FMV to its end and two full attract cycles, the title back twice; L4 a Start skip early in the FMV and one attract cycle).

### 46.1 How the player feeds and ends a movie (read from our split's asm; role names Unofficial)

| Address | What it does |
|---|---|
| `func_001C5188` main loop | reads the PSS 64 KiB at a time, demuxes with `sceMpegDemuxPssRing`; after Start (16 pictures in) sets the decoder state to 1 (`func_001C8970`) on every pass; leaves the feed loop when fewer than 5 bytes are left or the state is 3; then `while (func_001C8A30() == 0) yield;` (0x001C5340 / 0x001C5348); then waits until `func_001C8B00` (ring empty and `sceMpegIsRefBuffEmpty`) or state 3; then the playing flag 0 (`func_001C6FD0`) |
| `func_001C6FE0` | video stream callback: copies the packet into the ring only if it fits (`func_001C71E0`, all or nothing), adds its length to R5 (`func_001C8928` -> `func_001C7988`) |
| ring at `0x0034D0B0` | R0 buffer, R1 DMA tag list, R2 128 sectors, R3 read sector, R4 queued sectors, R5 pending bytes, R6 262,144; free = (R2 - R4 - 2) x 2048 - R5 (`func_001C78A0`) |
| `func_001C8A30` | end of input: needs 4 free bytes, writes `00 00 01 B7`, pads R5 to a sector (`func_001C80D0`), state 0 -> 2 |
| `func_001C8CA8` (Nodata) | sends audio (`func_001C5B38`, as Background), yields, `func_001C79D8`: stops channel 4 (CHCR 5), counts the sectors read from its MADR (`func_001C7538`), frees them (R3, R4), commits the full pending sectors as REF tags ending in a REFE, restarts the DMA (CHCR ID 3 + STR) |
| `func_001C8B48` decoder thread | `func_001C8BB8`: until `sceMpegIsEnd` or state 1, wait for a display slot, `sceMpegGetPicture`, mark the slot full, yield; then `sceMpegReset`; busy-waits **without yielding** at 0x001C8B80 until the display queue is empty; state 3 |

### 46.2 Runs (console hidden, muted, window on the secondary monitor, killed by PID; `C:\rs\recomp\scripts\er335_run.ps1`, logs `work_er335\logs\live\er335_<tag>_*`, shots `shots\er335_*`)

| Run | Start | Build | Input | Result |
|---|---|---|---|---|
| D1 | Thu 20:40 | as shipped + log | none, 6 min | **froze**: 5th movie (attract cycle 2, Agetec), v=11818: decoder state 0 -> 3 (never 2), queue 0, playing flag stuck at 1 |
| A1-A10 | Fri 03:25 | + log, auto Start | Start at 18-77 s of the FMV | 10 of 10 skips clean (slice on, as upstream) |
| C1 | 03:38 | + log and dumps | none, 8 min | **froze** at the same point (v=11812); main thread at ra 0x001C5348 (the `func_001C8A30` loop), decoder done; ring R3 = R4 = 0, R5 = 260,628 |
| F1 | 03:48 | parts 1-2 | none | froze at the 1st movie: the overshoot made the game commit 129 sectors into a 128-sector ring (F2's sink trace) |
| F3 | 03:56 | + part 3 as one invocation sequence | none | stopped at 10 s: "EE invocation stack space exhausted" (one stack per sequence entry); part 3 rewritten as a chain |
| F4 / F5 | 04:00 / 04:02 | + part 3 (chain); F5 + part 5 | none | the 1st movie's last 4-5 pictures cut: the 'ring empty' exit came true early (instant sink; F4 also time-sliced into the decoder's spin); Nodata limited to an open stream |
| F6 | 04:07 | parts 1-3, 5 | none | 7 movies clean, then "EE invocation stack space exhausted" at about 300 s: the callback list grew per movie (F7 trace: 2, 4, 6, 8 stacks per decoder thread); parts 4 and 6 added |
| F8 | 04:22 | parts 1-6 | none, 10 min | **13 movie endings, all 2 then 3, 0 stalls / errors; 4 callback stacks in all** |
| B1-B10 | 04:33 | parts 1-6, auto Start | as A | 10 of 10 clean (B1-B10, Start at 18-77 s: decoder state 1, then 3 with the queue drained, then playing flag 0; as shipped, batch A was also 10 of 10, the skip freeze being rare) |
| L1 | 09:54 | final (patch 36, no diagnostics), pad, card 2 | LuciDin: Start in the FMV, CONTINUE, save 2, walk, pause menus | no freeze; closed at 130 s |
| L2 | 09:59 | the same | none: the FMV to its end, attract cycle 1, start of cycle 2 | no freeze; closed at 220 s |
| L3 | 10:04 | the same | none (LuciDin: no Start): the FMV to its end, two full attract cycles (title back at 170 s and 270 s) | no freeze; closed at 290 s |
| L4 | 10:10 | the same | Start early in the FMV (title from 20 s), one attract cycle (Agetec, FromSoftware logo, demo, title at 110 s) | no freeze; closed at 115 s |

### 46.3 The change (patch 36, `er335_mpeg_ipu_ring.patch`; all parts default on)

| Part | File | What | Switch to the original |
|---|---|---|---|
| 1 | `Stubs/MPEG.cpp` | `sceMpegGetPicture` calls the Nodata callbacks (type 1), then the Background ones, on the calling thread, while the video stream has not ended (`streamEnded` / ER-046's `videoEndedAtSequenceEnd` clear); the callback data's type word is the callback's own | `PS2X_MPEG_NODATA=0` |
| 2 | `ps2_memory.cpp` / `.h` | a D4_CHCR (0x1000B400) write with STR completes at once: normal mode MADR += QWC x 16; chain mode walks the source tags from TADR (refe, cnt, next, ref, refs, call / ret with the ASR slots, end; IRQ with TIE; a 65,536-tag guard); QWC 0, CHCR.TAG = the last tag's upper half, STR clear, D_STAT CIS4, DMAC cause 4 | `PS2X_IPU_SINK=0` |
| 3 | `Stubs/MPEG.cpp` | `sceMpegDemuxPss` / `DemuxPssRing` set their return value, then run their stream callbacks in order on the calling thread, each started from the completion of the one before (one invocation depth) | `PS2X_MPEG_SYNC_CB=0` |
| 4 | `Stubs/MPEG.cpp` | `sceMpegCreate` clears the struct's registered callbacks | `PS2X_MPEG_CREATE_RESET=0` |
| 5 | `Kernel/EeScheduler.cpp` | no round-robin slice between threads of equal priority (a thread runs until it waits, yields or is outranked) | `PS2X_EE_TIMESLICE=1` |
| 6 | `Kernel/EeScheduler.cpp`, `ee_scheduler.h` | a deleted thread's invocation stacks go to a free list and are reused | `PS2X_EE_STACK_REUSE=0` |

### 46.4 Not verified / Unconfirmed / Unofficial

- **That the PS2 kernel never time-slices equal priorities** (part 5): the SCE kernel's documented behaviour as I know
  it, not measured on PCSX2 in this project (Unconfirmed). Part 5 changes scheduling for the whole game: LuciDin's L1 (CONTINUE, save 2, the corridor, the pause menus) showed nothing wrong; nothing longer was played with it (cutscenes, combat, other areas: not run).
- **The HLE model of the IPU side** (Unofficial): Nodata once per `sceMpegGetPicture` while the stream is open, and
  an input DMA that completes at once. Real libmpeg calls Nodata when the IPU's FIFO wants data and the DMA runs at
  the decoder's pace; what the game sees differs only in how full its ring is (emptier than on the console). The end
  order (2 then 3) matches ER-018's PCSX2 log; the gap between them is now longer (about 160 VBlanks for the attract
  Agetec movie, 32-42 before), since the main thread is no longer held back by a full ring (PCSX2's gap: not measured).
- **Whether the game installs a DMAC 4 handler** (the sink raises cause 4): not looked up.
- **R4b's FMV freeze** (Hardware, check mode, about 86 s) has this signature but no dump; the FMV's end is at 77-98 s.
- **The R5 overshoot's path** (two callbacks interleaved by the time slice) is a reading from the code and the counts.
- **Not changed, written down:** `EeScheduler::dispatchIrq` drops an INTC / DMAC interrupt whose cause is masked
  (the PS2 keeps it pending until Enable); the player masks DMAC 2 and INTC 2 around each slot update, but no drop
  was seen during playback (D1: drops only in the logo stage, where the player masks DMAC 2 on purpose).
- **Not run:** the Hardware renderer (the cause is renderer-independent), sound (muted), `ps2x_tests`, PCSX2.
- **ER-059** (the FMV's end time varies) is not settled here: the variation follows the host clock (spike 9.2).
- **Unofficial labels:** the six switches, the `[er335]` log lines (diagnostic only, removed), the ring word names
  R0-R6, "sink".

### 46.5 Files

- Recomp: `patches/er335_mpeg_ipu_ring.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 36, this section.
- Outside git, `C:\rs\recomp\work_er335\`: `base\` (the six files as shipped with patch 35), `pre_diag\`,
  `scripts\` (`er335_ipu_fix.py`, `er335_fix.py`: the patch's edits; `er335_apply.ps1`; diagnostics `er335_diag.py`,
  `er335_sinkdiag.py`, `er335_autostart.py`), `patchgen\`, `logs\` (builds, `live\`), `readme_row_draft.txt`;
  `C:\rs\recomp\scripts\er335_run.ps1`, `er335_trials.ps1`, `er335_trials.py`.
- `game_build`: patch 36 applied, no diagnostics, all targets rebuilt Fri 4 Dec 04:48 (Software the default).

## 47. ER-324: the HF tile raster walks its list a subgroup-width at a time; Status Detail at 60 FPS; the profile's first window (ER-305 follow-up 2, ER-323 follow-ups 1 and 3) (Fri 4 Dec 2026)

Written by ER-324 (Opus 5.5, high), Fri 4 Dec 2026, 10:18 to about 13:00 Eastern (paused 10:36-10:41 after six GPU
driver resets that its own experiment caused, 47.6); LuciDin drove the live run (11:01). Question (handoff ER-324,
spikes 43.8 and 45.9): the hardware-float (HF) tile raster is the gameplay GPU bound (167 of 240 ms over ER-305's 25
captures): can it run faster with identical output? What holds Status Detail at 50-60 FPS in Hardware, and can it
reach 60? And why is the first `PS2X_GS_HW_CMDPROF_EVERY` window's GS-wait figure a wrapped number?

**Short answer: yes; it is at 60 now, with no margin; and found.**
- **The raster is 21 % faster on the 25 captures** (169.9 -> 133.9 ms; GPU busy 240.3 -> 202.6 ms), with the same end
  VRAM and frames everywhere. A subgroup now reads its tile's list a subgroup-width at a time and draws only the
  entries whose box meets its own pixels (a ballot), instead of every invocation reading every entry: in gameplay only
  about 7 % of the subgroup-entries ever held a pixel of the subgroup.
- **Status Detail ran at 60 FPS in Hardware** in the live run (from its pass and draw counts: 120 of its 381-pass
  frames per 2 s; ER-323 measured 50-60), but with the GPU 97.9 % busy. Its bound is the per-command cost of 381
  passes a frame (240 cache-order and 140 transfer breaks, each pass a chain of small commands behind full barriers),
  not the raster: there the raster costs 5.0 ms a frame before and after this change. So the 60 is not this card's
  doing, and nothing is left in reserve.
- **The wrapped wait figure**: the first profile window started during the start-up self-test, on the thread that
  creates the renderer, whose own wait counter (about 333 ms of self-test waits) was then subtracted from the GS
  thread's. Windows now start after the self-test and count one thread's waits; checked live.
- **Proofs**: replay matrix 1,184 replays, 481 of 481 Hardware / Software pairs equal (ER-281's raster and the five
  older switches 37 / 37 each); fuzzer 120,000 steps, 0 differences; HF optest 66.2 G cases, 0 mismatches; three
  negative controls caught (one of them missed by the fuzzer); the 18 earlier shaders' SPIR-V byte-identical.

The thirty-seventh local patch `er324_gs_hf_ballot.patch` works inside the Hardware renderer (a player setting of the
port since LuciDin's ruling of Fri 4 Dec 2026; Software stays the default). Inside it the new raster is the default;
`PS2X_GS_HW_HFRASTER=old` keeps patch 30's. Software is unchanged. Change: `tools/recomp/ER-324_gs_hf_ballot.md`.

### 47.1 Where the HF raster's time goes

There is no profiler on this machine (spike 39.1), so the raster was taken apart by experiment on five captures
(ER-141 beach, ER-270 beach 6, cutscene (ship), cutscene (boat), ER-280 cutscene 1), with the per-command profile.
Replays are noisy when the desktop shares the GPU (single replays up to 3x their minimum), so every comparison below is
interleaved rounds (A B C A B C ...) and the minimum per capture (`scripts/exp2.sh`, `minraster.py`). Shader variants
were loaded without a rebuild through a new diagnostic, `PS2X_GS_HW_SPVDIR`; `PS2X_GS_HW_SPVDIR_LATE=1` swaps them in
only after the start-up self-test, for variants that are wrong on purpose (timing a part of the shader, negative
controls).

| Variant (exact unless marked: same end VRAM in every replay) | Registers / shared-memory spill | Raster ms, sum of minima |
|---|---|---|
| patch 30 (ER-281's `gs_tile_hf`) | 128 / 0 | 51.4-54.6 (per set of rounds) |
| diagnostic, not exact: the list walk only (no pixel work; late) | 27 / 0 | 12.8 |
| the pixel's frame and Z words kept in registers for the whole list (written back once) | 128 / 25.6 KB per workgroup | 60.9 |
| an entry no lane of the subgroup draws skipped (`subgroupAny`), with 8 x 4 subgroup blocks | 128 / 0 | 53.7 |
| 64- or 128-invocation workgroups | 96 / 8.4-16.9 KB | 60.2 |
| plain loads and stores for 4-byte frame / Z words (each belongs to one pixel inside a pass) | 128 / 0 | 51.6 (noise) |
| the records through a `readonly restrict` view | 128 / 0 (the same code) | - |
| **the ballot walk** (the subgroup reads the list a subgroup-width at a time) | 127 / 0 | **41.5** (patch 30 in the same rounds: 51.4) |
| the ballot walk with 32 x 8 strips (one tile row per subgroup) | 127 / 0 | 42.3 (rows in the same rounds: 42.1) |
| **the ballot walk, the box taken from the lane that read it** (`subgroupShuffle`; patch 37) | 128 / 0 | **39.6** (patch 30 in the same rounds: 54.6) |

What it shows:
- **The walk was about a quarter of the raster** (12.8 of about 51 ms, even at 27 registers), nearly all of it idle.
  A CPU count from the pass log of ER-270 beach 6 (`lanes.py`, dry run) gives 740,800 subgroup-entries walked, 52,701
  of them with a pixel of the subgroup in the box (7.1 %), and in those 53 % of the lanes busy (ER-281's 16 x 2 rows;
  8 x 4 blocks: 9.1 % and 41 %; 32 x 1 rows: 6.4 % and 59 %).
- **The shader is at the compiler's register cap.** The driver gives the 256-invocation workgroup 128 registers and no
  spill; every variant that keeps more state spills to shared memory and loses more than it gains, and smaller
  workgroups get only 96. A pass is about 20 tiles (80 workgroups), so a dispatch is short and ends with its slowest
  tile.
- **The atomics are not the cost.** A pixel meets 1-3 primitives in a pass, so keeping its words in registers saves
  little, and plain 4-byte access changed nothing measurable. Neither is in the patch.

### 47.2 The change (patch 37)

- **`gs_tile_hf2.glsl`** (new, with the wrappers `gs_tile_hf2_rte.comp` / `_rtz.comp`): ER-281's HF tile raster with
  a new walk. The subgroup takes the rectangle of its own pixels (`subgroupMin` / `subgroupMax` of x and y). For each
  chunk of the list a subgroup-width long, lane k reads entry j0 + k (its primitive and box) and tests the box against
  that rectangle; a ballot gives the entries that meet it, and the subgroup runs ER-281's per-entry body, unchanged,
  for those entries, lowest bit first, with the primitive and box taken from the lane that read them
  (`subgroupShuffle`). The workgroup (a 16 x 16 quarter of a tile) and its pixel layout are ER-281's, so the deferred
  list and `gs_tile_defer.comp` are unchanged.
- **Host** (`gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`): pipelines `gs_tile_hf2_rte` / `_rtz`; the switch
  `PS2X_GS_HW_HFRASTER` (unset = new, `old` = ER-281's shader); the start-up line `[er324] HF tile raster: ...,
  workgroups per tile 4/4`. The HF tile dispatch's workgroups per tile come from the module's own LocalSize (256 -> 4,
  128 -> 8, 64 -> 16; any other size refuses the pipeline, so a shader can never be dispatched with another shape: the
  safeguard after 47.6). Diagnostics, off by default: `PS2X_GS_HW_SPVDIR`, `PS2X_GS_HW_SPVDIR_LATE` (47.1).
- **Why it is exact.** An entry whose box misses the subgroup's rectangle misses every pixel of the subgroup, so in
  ER-281's walk every invocation of the subgroup skips it: nothing drawn, nothing deferred, the subgroup's key 0 (no
  atomicMax). Every other entry runs ER-281's body, unchanged, and for each pixel in list order. The subgroup operations
  are in uniform control flow (the ballot and its bit loop are the same for the whole subgroup); any subgroup size
  works (a uvec4 ballot).
- **Unchanged**: the 18 earlier shaders compile to byte-identical SPIR-V (their headers' SHA-1 against the build
  before, `a_spv_sha1.txt`); Software; the CPU dry runs of all 36 earlier captures equal ER-323's line for line (passes,
  dispatches, submissions; worst submission estimate 305.0 ms).

### 47.3 Status Detail (live run R1 and its capture)

R1 (11:01-11:03, LuciDin drove; Hardware HF with patch 37, `PS2X_GS_HW_CMDPROF_EVERY=2`, console hidden, muted, window
on the secondary monitor, pad on, card 2 = `p.ps2`, save 2; `C:\rs\recomp\scripts\er324_run.ps1`, log
`work_er324\logs\live\er324_R1_stderr.txt`, shots `shots\er324_R1_*`): CONTINUE, the slot list, save 2, the pause
menu, Status Detail for about 42 s (profile windows 19-39), F9 there (capture
`E:\Claude\Project Ringsmith\captures\gs\er324\gs_20261204_110216_0`), back to the save room.

The capture replays to its live end VRAM through Software, the new raster and ER-281's. One Status Detail frame: **381
passes for 400 draws** (breaks: cache order 240, transfer 140), 796 CLUT loads, 572 uploads, 3,772 commands. Live,
the Status Detail windows ran 45,300-46,300 passes and 47,300-48,700 draws per 2 s, that is 120 such frames per 2 s:
**60 FPS** (derived from the counts; no frame counter in this build). Per frame (window 25 / 120):

| Kind (command profile, a command's time includes its barrier wait) | GPU ms per frame |
|---|---|
| HF tile raster (381 dispatches, 1-4 primitives each) | 5.0 |
| CLUT loads (796) | 3.5 |
| uploads (572, 172 of them walked) | 2.7 |
| `gs_pass_aux` (381) | 1.7 |
| fills (scratch and other) | 1.4 |
| copies into the pass buffer | 1.0 |
| `gs_tile_defer` (381, empty) | 1.0 |
| **total** | **16.3 (97.9 % of the window)**; the GS thread waits on the GPU about 1.48 s in every 2 s |

ER-323's R2 (ER-281's raster, temporary counters build) had the raster at about 575 ms and the CLUT loads at about
425 ms per 2 s at 56.8 FPS (50-60): 5.1 ms a frame of raster, the same as here, since a pass of 1-4 primitives has no
list to walk. So patch 37 does not explain 56.8 -> 60 (R2 had the counters build; R1 had none). What bounds Status
Detail is the number of passes and their fixed commands (about 9.9 commands, 43 us of GPU per pass), not arithmetic:
fewer passes (the 240 cache-order breaks: a TEXFLUSH after each textured glyph, spike 43.2) would give it a margin.

### 47.4 The profile's first window

ER-323 (45.2) saw the first window's wait figure wrap (18446744073375.4 ms in its R2). Cause, from a replay with
1/100 s windows: the first window starts at the first backend call that checks it, and that call is in the start-up
self-test, on the thread that creates the renderer; `threadWaitNs()` is per thread, so the window's start figure (that
thread's waits, about 333 ms of self-test) was later subtracted from the GS thread's smaller figure. The window also
counted the self-test's commands. Now: no window before `resetStats()` (after the self-test), and a window remembers
the thread its start figure belongs to; if another thread checks it, the figure is re-based onto that thread and the
line says "(from its first call on this thread)". R1's first window: "GS thread waited for the GPU 0.8 ms (from its
first call on this thread)", and every later window is plain.

### 47.5 Proofs

**Replay matrix** (11:10-11:45, the final build, one GPU job; ER-305's `matrix.sh` / `agg.py` plus one replay per
capture with `PS2X_GS_HW_HFRASTER=old`, "hwhfold"; 37 captures, the Status Detail capture new; `matrix.txt`,
`matrix_agg.txt`): 1,184 replays.

| Result | Count |
|---|---|
| Hardware (HF, the new raster) / Software pairs with the same end-VRAM SHA-256 and presented-frames digest | **481 of 481** |
| ER-281's raster / old record tracking / sync submission / SF raster / serial CLUT / ordered uploads against Software | **37 / 37** each |
| Check-mode replays with a mismatch | 0 of 296 |
| Settings where thread modes disagree | 0 |
| Hardware replays not on the Hardware renderer | 0 |
| Latch mismatches against the live run | ER-274's known set only, on every renderer |

Besides the matrix: every experiment and timing replay of this card ended with the same end VRAM as patch 30's.

**Fuzzer** (`er276_gs_fuzz --hw --xfer`, 11:45-12:24, `fuzz_campaign.txt`, `fuzz_jobs.txt`; ER-323's shape at a
capped step budget):

| Runs | Steps | Primitives | CLUT loads | TEXFLUSH | Transfers / clears / writes | Pixel-primitive pairs in HF / redrawn in SF after a deferral | Differences |
|---|---|---|---|---|---|---|---|
| 8 HF and 1 SF; `--clut`, `--runs 40 / 200`, `--big --spread`, `--mx game`, `--stack 40`, `--stack 200 --mx game`; one with `PS2X_GS_HW_HFRASTER=old`, one with `PS2X_GS_HW_CLUT=serial` (seeds 841-849) | **120,000** | 78,022 | 28,609 | 1,921 | 14,552 | 18,427,084 / 5,235,749 | **0** |

**HF optest** (`er281_hf_optest --seed 3241`, 12:24, `optest_full.txt`; the per-operation HF = SF proof, unchanged
code, run against this build): 66,244,509,696 cases in both rounding modes, **0 mismatches**.

**Negative controls** (`scripts/mkplants.py`, `neg.sh`, `neg_results.txt`): planted copies of `gs_tile_hf2.glsl`,
loaded at start (the self-test sees them) and late (only after it); captures ER-270 beach 6, cutscene (ship), Status
Detail; fuzz seed 830 `--stack 40`, 3,000 steps:

| Plant | Start-up self-test | Captures (late) | Fuzz (late) |
|---|---|---|---|
| none | passes | 3 of 3 = live | 0 differences |
| N1 the subgroup's rectangle one pixel narrow on the right | passes | **caught** by cutscene (ship) | **caught**, step 9 |
| N2 the entries that meet it in reverse order | **refuses** (Hardware does not start) | **caught** by all 3 | **caught**, step 4 |
| N3 every other chunk of the list skipped | passes | **caught** by beach 6 and cutscene (ship) | **not caught**, also with `--stack 200` (blocks up to 123 boxes) and `--mx game` |

N3 shows a fuzzer gap: in `--stack` runs about a third of the primitives are deferred by the host's flag (FTZ / DAZ),
so nearly every pixel goes to the soft-float redraw (which walks the whole list) before entry 32. The captures catch
it. A fuzz mode with deep lists of HF-cleared primitives only belongs to ER-326.

### 47.6 GPU safety, and the 10:36 pause

- **The pause.** At 10:36:00-10:36:18 six `nvlddmkm` events 153 (GPU resets), one per replay of an experiment run.
  Cause (confirmed): a temporary experiment switch for the HF dispatch's workgroups per tile was fed from a script
  variable named `GROUPS`, a bash built-in (the user's group ids, 197609), so every HF tile dispatch asked for 197,609
  workgroups per tile; those past the pass's tiles read garbage lists and ran past the 2 s limit. Every replay fell
  back to Software (ER-280's fallback). The watchdog (armed 10:24:07, proven 10:24:01) fired at 10:36:11 and killed
  the jobs; one more replay started because the driving script was not on its kill list. The GPU was idle and normal
  at 10:36:40; the game exe had not been rebuilt. PAUSE note written, the dispatcher told; LuciDin: "Resume" (10:41).
- **Safeguards after it** (LuciDin's, through DISP-09): no bash built-in names for script variables; the switch
  removed, and the workgroups per tile taken from the module's own LocalSize with any other size refused before any
  dispatch (proven on the CPU with a module patched to 32 x 1 x 1: "workgroup size not 64, 128 or 256", Software);
  the start-up line echoes the effective count; `exp.sh`, `chain.sh`, `neg.sh` added to the watchdog's kill list and
  a watchdog check before every replay; the watchdog re-proven by a planted `DEVICE_LOST` line (10:41:46) and re-armed
  (PID 60912); CPU dry runs before the GPU runs.
- **After the resume**: one GPU job at a time, 0 driver events, 0 `DEVICE_LOST` in any log, no Software fallback; the
  watchdog stopped at 12:27 without firing. GPU load kept low while iterating (5 captures, a few seconds per variant);
  the long runs (matrix, fuzz) only with LuciDin's yes.

### 47.7 Speed

The per-command profile of ER-305's 25 gameplay / cutscene / in-game menu captures, two interleaved rounds of ER-281's
raster ("old") and patch 37's ("new"), 12:24-12:27, the minimum per capture (`timing25.txt`); every replay ended with
the same end VRAM:

| Capture | Raster ms old -> new | GPU busy ms old -> new |
|---|---|---|
| ER-141 corridor | 3.91 -> 3.21 | 6.48 -> 5.79 |
| ER-141 beach | 7.69 -> 5.72 | 11.03 -> 8.76 |
| ER-270 beach 1 | 4.63 -> 3.69 | 7.42 -> 6.47 |
| ER-270 beach 2 | 6.96 -> 5.23 | 10.11 -> 8.30 |
| ER-270 beach (far cliff) | 2.77 -> 2.37 | 4.75 -> 4.36 |
| ER-270 beach 4 | 3.28 -> 2.75 | 5.18 -> 4.63 |
| ER-270 beach 5 | 5.35 -> 3.97 | 7.99 -> 6.54 |
| ER-270 beach 6 | 11.13 -> 8.01 | 13.78 -> 10.66 |
| story picture to cutscene | 11.56 -> 7.89 | 16.07 -> 11.33 |
| cutscene (ship) | 11.70 -> 9.28 | 15.01 -> 12.60 |
| cutscene (Cain in the boat) | 9.12 -> 6.65 | 12.60 -> 9.84 |
| cutscene start | 9.12 -> 7.18 | 12.72 -> 10.74 |
| cutscene (ship) 2 | 12.00 -> 9.19 | 15.38 -> 12.97 |
| cutscene (boat) | 12.53 -> 9.48 | 15.65 -> 12.48 |
| save room | 1.00 -> 0.90 | 2.20 -> 2.10 |
| beach (ER-276) | 4.33 -> 3.31 | 6.71 -> 5.62 |
| ER-142 menu 0 / 1 / 3 | 1.18 / 1.95 / 1.51 -> 1.07 / 1.75 / 1.34 | 2.95 / 3.69 / 3.22 -> 2.83 / 3.46 / 3.02 |
| ER-142 corridor | 4.01 -> 3.22 | 7.69 -> 6.83 |
| ER-280 cutscene 1 / 2 | 8.70 / 8.82 -> 7.05 / 7.27 | 12.27 / 11.71 -> 10.56 / 10.16 |
| ER-280 corridor | 2.56 -> 2.17 | 4.25 -> 3.86 |
| ER-280 cutscene (SF) | 11.29 -> 11.34 | 15.20 -> 15.30 |
| ER-280 cutscene (serial) | 12.74 -> 9.91 | 16.24 -> 13.43 |
| **25 captures** | **169.85 -> 133.90 (-21 %)** | **240.29 -> 202.63 (-16 %)** |

The old column matches ER-305's after-figures (166.6 ms raster, 239.7 ms busy). Cutscenes and beaches gain most (deep
tile lists); menus and the save room little; ER-280 cutscene (SF) not at all (why: not examined). Live gameplay was not
re-timed: the game thread caps 3D at 30-60 FPS (spike 44.4), and the cutscene dips (ER-332) are their own card.

### 47.8 What bounds the Hardware renderer now

| Where | Bound | Reading |
|---|---|---|
| gameplay / cutscene GPU | the HF raster, now 134 of 203 ms over the 25 captures; the shader at 128 registers, a dispatch ending with its slowest tile | the per-pixel work itself (the walk is gone); register pressure decides what else can help |
| per-pass fixed | the blob copy (ER-325) and the full barrier per command | design 5.2's dedup; dependency tracking (not attempted) |
| Status Detail (and other glyph screens) | 381 passes a frame, 240 of them cache-order breaks (TEXFLUSH after each textured glyph), about 9.9 commands per pass: 16.3 ms of GPU a frame, 60 FPS with no margin | fewer passes: CLUT loads / TEXFLUSH inside a pass (ER-305's P1 design, `work_er305\NOTES.md`) |
| movies | per-upload dispatch cost | fine live (60 FPS) |

### 47.9 Files

- Recomp: `patches/er324_gs_hf_ballot.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 37,
  `tools/recomp/ER-324_gs_hf_ballot.md`, this section, a line in `docs/gs_compute_design.md` 5.2.
- Patch 37's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_tile_hf2.glsl`, `gs_tile_hf2_rte.comp`,
  `gs_tile_hf2_rtz.comp`; changed `CMakeLists.txt`, `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`.
- Outside git, `C:\rs\recomp\work_er324\`: `a\` (the files before, `a_sha1.txt`), `a_spv\` (the SPIR-V headers before,
  `a_spv_sha1.txt`), `pre\` (the exes before), `spv\` (the variants), `neg\` (the plants), `draft\` (the experiment
  shaders), `scripts\` (watchdog, prof, profsum, exp, exp2, minraster, cmp, pipecheck, lanes, mkbad, mkplants, neg,
  dry_all, matrix, agg, fuzz_campaign, chain_final, make_patch37, build, build_optest, and the edit scripts), `logs\`
  (`prof\`, `dry\`, `neg\`, `live\`, `incident_1036\`, the builds, the watchdog's output), `fuzz_logs\`, results
  (`prof_*.txt`, `dry_new.txt`, `neg_results.txt`, `matrix.txt`, `matrix_agg.txt`, `fuzz_campaign.txt`,
  `optest_full.txt`, `timing25.txt`), `PAUSE.md`, `NOTES_run.txt`; `C:\rs\recomp\scripts\er324_run.ps1`; capture
  `E:\Claude\Project Ringsmith\captures\gs\er324\`.
- `game_build`: patch 37 applied, all targets rebuilt at 11:05 (Software the default, no temporary counters); the live run R1
  used the 11:00 build, which differs only by the start-up line's workgroup count.

### 47.10 Not verified / Unconfirmed / Unofficial

- **Status Detail's 60 FPS** is derived from pass and draw counts (120 frames of 381 passes / 400 draws per 2 s), not
  from a frame counter; that every Status Detail frame has the captured frame's 381 passes is a reading.
- **Why 56.8 -> 60** on Status Detail: not this patch (its raster time there is unchanged); R2 ran the counters build
  (Unconfirmed as the cause).
- **Live gameplay** was not re-timed with the new raster (replay GPU time only).
- **The fuzzer misses N3** (47.5); the captures catch it.
- **One GPU** (RTX 3050, driver 610.47); replays with the desktop beside them, minima of interleaved rounds.
- **ER-323's R1 screenshots** (`shots\er323_R1_002s` to `_136s`) were overwritten by this card's R1 (its run script
  still had ER-323's file name; fixed); ER-323's contact sheet `work_er323\R1_sheet.png` and its shots from 138 s on
  are intact.
- **Unofficial labels:** `PS2X_GS_HW_HFRASTER`, `PS2X_GS_HW_SPVDIR`, `PS2X_GS_HW_SPVDIR_LATE`, ballot walk, the
  `[er324]` lines, the plant names N1-N3, the variant names of 47.1.

## 48. ER-347: a live frame counter in the run scripts and the title bar (ER-324 follow-up 3) (Fri 4 Dec 2026)

Written by ER-347 (Opus 5.5, medium), Fri 4 Dec 2026, 15:15 to 15:46 Eastern; LuciDin drove the live runs
(15:37 and 15:41). Question (handoff ER-347): give every run a measured FPS (presented frames and guest VBlanks per
second, if cheap the game and GS threads' busy time), Software and Hardware, with no counters build and no measurable
cost. Scope added during the card (LuciDin via DISP-09, after L1 had started): the same numbers in the window's title bar.

**Short answer: done as patch 38.** The window title reads `Eternal Ring | Software | 60 FPS (VBlank 60)` (renderer as
running, measured game frames, guest VBlanks), on by default in a window; `PS2X_FPS_LOG=1` adds one `[fps]` line a
second to stderr with the threads' CPU ms. The game-frame count equals ER-272's counters frame for frame in the same
run (3,443 against 3,440 over 58 s; 0 seconds differing by more than 2), and the live run's spots match the counters
build's figures (spike 44). Nothing the game or the renderers compute changes (it only counts and reads clocks).

### 48.1 What it counts (patch 38)

| Field | Meaning | Where |
|---|---|---|
| title `N FPS` / log `frames` | game frames per second: DISPFB1 changes seen at guest VBlanks (ER-272's definition; a frame the game flips to) | game thread, `EeScheduler::processEvent` VBlankStart |
| title `VBlank M` / log `vb` | guest VBlanks per second (60 while the game keeps host time, ER-029) | same |
| `latch` | presenter latches of a new presentation frame (a new VBlank tick seen) | presenter loop (main thread) |
| `pres` | presenter window iterations (raylib `SetTargetFPS(60)`) | same |
| `game_ms` / `gs_ms` | the game / GS thread's CPU ms in that second: `QueryThreadCycleTime` cycles over the TSC rate measured in the same second (`GetThreadTimes`, which ER-272 used, moves in 15.6 ms steps); `-1` when the thread does not run | presenter loop, log only |

- Printed once a wall second from the presenter loop; counts are scaled to one second by the measured interval.
- **Title bar:** set with raylib `SetWindowTitle` from the presenter loop, which is the window's own thread (raylib's
  `InitWindow` and the loop both run on the main thread), so the DISP-09 rule (no `SetWindowText` from another thread)
  holds without a posted message. Not set in Fullscreen, Borderless or undecorated windows (no title bar; the port has
  none of these modes yet). The renderer name comes from the GS frontend, which notes Hardware when the Hardware
  renderer starts (a fallback to Software shows `Software`). `PS2X_FPS_TITLE=0` keeps the original title
  (`PS2-Recomp | SLUS_200.15`; checked, h6). A launcher option is ER-345's.
- **Defaults and cost:** title on, log off. Per guest VBlank: one cached bool test, two relaxed atomic load / stores and
  a compare; per presenter iteration: a bool test and one `steady_clock::now()`; once a second: an `snprintf` and one
  `SetWindowTitle` on the window's own thread (plus, with the log, two `QueryThreadCycleTime`, an `fprintf`, and a
  toolhelp lookup of the GS thread the first time). Estimated well under 0.01 ms per second of one core (from the
  operation counts; **not timed**: no A/B can resolve it against run-to-run noise). With both off nothing is counted.
- Files: new `include/runtime/er347_fps.h`, `src/lib/er347_fps.cpp`; changed `CMakeLists.txt`,
  `src/lib/Kernel/EeScheduler.cpp`, `src/lib/gs/gs_frontend.cpp`, `src/lib/ps2_runtime.cpp`. Patch 38
  `er347_fps_log.patch` (diff -ruN, after 37; the CRLF files keep their CRLF hunks, as patch 36), applied forward and
  in reverse to the files before / after (`make_patch38.sh`).

### 48.2 Run scripts

- `tools/recomp/run_live.ps1` (copy in `C:\rs\recomp\scripts`): the general live-run script, from
  `er324_run.ps1` with the work folder as a parameter (`-Work`, default `C:\rs\recomp\work_er347`); `PS2X_FPS_LOG=1` unless
  `-NoFps`, `-NoTitle` sets `PS2X_FPS_TITLE=0`; after the run it keeps the `[fps]` lines in
  `<work>\logs\live\<tag>_fps.txt` and prints them with a summary. Later cards copy it (or call it with
  their own `-Work`) instead of making another `erNNN_run.ps1`.
- `tools/recomp/fps_summary.py <log> [--every N] [--from T] [--to T]`: the `[fps]` lines as a table and the
  median / min / max of each field.
- Not changed: the older per-card `erNNN_run.ps1` copies (they still work; with patch 38 they show the title, and
  print the log line if `PS2X_FPS_LOG=1` is set before they run).

### 48.3 Proof against ER-272's counters (h2, headless, Software)

Patch 38 plus ER-272's temporary counters (`er347_diag.py apply`, backups in `C:\rs\recomp\work_er347\pre_diag`; removed and rebuilt
after, no `ER272D` string in the final exe), 60 s headless (logos, FMV, title, attract; no pad). `cmp_counters.py`
pairs each `[ER272D]` line (every 60 VBlanks) with the `[fps]` line covering the same second (the presenter's clock
starts about 1 s before the game's first VBlank, offset 1 line):

| Check | Result |
|---|---|
| lines | 58 `[ER272D]`, 59 `[fps]` |
| game frames over the 58 paired seconds | ER-272: 3,443; patch 38: 3,440 (sum of per-second rates) |
| seconds where they differ by more than 2 frames | **0** (the FMV and title transitions, 37.2 / 55.9 / 50.9 FPS, agree within 0.7) |
| game thread CPU ms per second | equal within the old counter's 15.6 ms steps (e.g. 959 / 957, 312 / 299) |
| GS thread CPU ms per second | equal within those steps (173 / 161, 265 / 261) |

Also checked headless: the log off prints no `[fps]` line (h4); the title on and off (h5, h6) with the same picture.

### 48.4 The live runs (LuciDin drove; console hidden, muted, window on the secondary monitor, pad on, card 2 = `p.ps2`, save 2)

Run tables per handoff item 7. L1 used the build before the title bar was added (log line only); L2 the final build
with the title. The GPU watchdog (`C:\rs\recomp\work_er347\scripts\watchdog.ps1`, proven first on a planted `DEVICE_LOST` line, which it
caught at once) ran for L2: no driver event, no `DEVICE_LOST`.

| Run | Start | Renderer | Route | Result |
|---|---|---|---|---|
| L1 | 15:37 | Software | logos, title, CONTINUE, slot list, save 2, save room, pause menu, stone corridor | 100 lines; closed by LuciDin at about 110 s |
| L2 | 15:41 | Hardware HF (patches 35-37 defaults) | the same, then on through the cave to the beach | 80 lines; title `Eternal Ring \| Hardware \| ... FPS (VBlank 60)` on every shot; closed at about 90 s |

Measured game FPS per spot (seconds read from the screenshots every 10 s), with ER-315's counters build (spike 44, A1
Software / B1 Hardware, patch 34) beside it:

| Spot | L1 Software | A1 (spike 44) | L2 Hardware | B1 (spike 44) | L2 game / GS thread ms per s |
|---|---|---|---|---|---|
| logos, title, FMV | 60 | 60 | 60 | 60 | 990 / 75 (the movie keeps the game thread busy) |
| memory-card slot list | 60 | 60 | 60 | 13.3 | 30-70 / 30-50 |
| save room | 60 | 59.6 | 60 | 51.2 | 345 / 135 |
| stone corridor | **40.0** | 38.9 | **60** | 55.2 | 740 / 560 |
| cave beyond the corridor | not reached | - | **30** (42-52 s, 60-64 s) | - | 490-540 / 145-440 |
| beach | not reached | 33.1 | 60 and 30-33 by view (66-80 s) | 45.1 | about 800 / 250-640 at 60; 530 / 620 at 30 |

Reading it:
- Software matches the counters build (40.0 against 38.9 in the corridor; 60 elsewhere). Hardware now holds 60 in the
  slot list, save room and stone corridor (patches 35-37 since B1).
- In Hardware the cave and some beach views sit at exactly 30 with neither CPU thread full (game about 50%, GS 15-65%): most likely the GPU is the bound there (**Unconfirmed**; not profiled; follow-up).
- VBlanks stayed at 60 throughout both runs (58.2-61.7 in single seconds).

### 48.5 Files

- Recomp: `patches/er347_fps_log.patch`, `patches/README.md` row 38, `tools/recomp/run_live.ps1`,
  `tools/recomp/fps_summary.py`, this section.
- Outside git, `C:\rs\recomp\work_er347`: `a\` (the files before, `a_sha1.txt`), `pre_diag\` (the counters' backups),
  `scripts\` (`edit_er347.py`, `edit_cycles.py`, `edit_title.py`, `er347_diag.py`, `cmp_counters.py`,
  `make_patch38.sh`, `build_game.bat`, `watchdog.ps1`, `docs_*.py`), `logs\live\` (h1-h6 headless, L1 / L2 live,
  each with `_fps.txt`), `h2_cmp.txt`, `shots\`, `build*.txt`, `pipecache.bin` (ER-324's copy).
- `game_build`: patch 38 applied, `ps2EntryRunner` rebuilt at about 15:40 (Software the default, no temporary
  counters, title bar on, log off).

### 48.6 Not verified / Unconfirmed / Unofficial

- **Cost** is estimated from operation counts, not timed (48.1).
- **The 30 FPS cave / beach views in Hardware**: GPU-bound is a reading (Unconfirmed); not profiled.
- **Fullscreen / Borderless**: the port has no such mode yet, so "no title there" is untested.
- **Pause menu** in L1 / L2: not told apart from the save room in the 10 s screenshots (60 throughout that stretch).
- **Spots** were read from screenshots every 10 s, not marked live.
- **Unofficial labels:** `PS2X_FPS_LOG`, `PS2X_FPS_TITLE`, the `[fps]` field names, the spot names (stone corridor,
  cave), `run_live.ps1`.

## 49. ER-354: dip survey, where the port falls below 60 FPS and why (ER-347 follow-up 1) (Fri 4 Dec 2026)

Written by ER-354 (Opus 5.5, medium, Ultracode off), Fri 4 Dec 2026, 15:50 to 22:00 Eastern (idle between
15:55 and 21:36); LuciDin drove the live runs (21:36-21:55). Question (handoff ER-354): where does the port drop below
60 FPS, Software and Hardware, and which worker binds there (game thread, GS-thread host, GPU and which GPU commands),
so that each dip maps to the card that fixes it. No code change; `game_build` untouched (patch 38, as shipped).

**Short answer: the Hardware dips are not GPU-bound.** At every spot where Hardware falls below 60 the GPU is 20-35%
busy and the GS thread waits on it about 2-5 ms per second. The bound is CPU time per frame crossing one VBlank
(16.7 ms): the game thread runs 15-20 ms per frame in the cave and at the beach, and at the beach the GS-thread host
also runs about 17.5 ms per frame. The game flips on VBlank, so a frame that misses one waits for the next, which is
why the dips sit at exactly 30 (or 40-50 when frames alternate). "Neither CPU thread full" (ER-347, 48.4) is the idle
half of that wait, not a sign that the GPU binds (ER-347's reading, Unconfirmed there, is refuted). The water views
(the beach sea, the waterfall) are the heaviest spots in both renderers, as LuciDin guessed; in Hardware the extra
cost is primitives (22,000-28,000 per frame at the beach against about 15,000 in the cave tunnels), not texture
animation (uploads and CLUT loads take 0.2-1.5 ms of GPU per frame). In Software the software GS raster binds on
the water (GS thread 94-97% busy: waterfall 13 FPS, beach sea views 29).

### 49.1 Runs (card 2 = `p.ps2`, save 2; console hidden, muted, window on the secondary monitor, pad on)

Script `tools/recomp/run_live.ps1 -Work C:\rs\recomp\work_er354` (FPS log on, title on). Hardware runs with
`-CmdProfEvery 2` (`PS2X_GS_HW_CMDPROF_EVERY=2`) and `-Capture` (F9). GPU watchdog
(`work_er354\scripts\watchdog.ps1`, proven first on a planted `VK_ERROR_DEVICE_LOST` line, caught in 5 s) ran for
H1-H3: no driver event, no `DEVICE_LOST`.

| Run | Start | Renderer | Route | Result |
|---|---|---|---|---|
| S1 | 21:36 | Software | save room, stone corridor, Waterfall Cavern (the whole cave, the waterfall, the pool), pause menu, back through the corridor, the beach | 249 lines; closed at 250 s |
| H1 | 21:44 | Hardware, **soft-float raster (my slip: `-Arith hf` left out; `PS2X_GS_HW_ARITH` unset = `sf`)** | logos, title, save 2, save room | 2.9 FPS in the save room, GPU 98-99% busy (`gs_tile` 2,050 ms per 2 s window); closed at about 115 s. Not a game fault; kept as a finding (49.4) |
| H2 | 21:47 | Hardware HF (patches 35-38 defaults) | save room, stone corridor, Waterfall Cavern up to the waterfall; F9 x3 | 166 lines; closed at 167 s before the beach |
| H3 | 21:53 | Hardware HF | save 2, corridor, the beach (sea, shore, cliffs); F9 x2 | 108 lines; closed at 110 s |

Spot names: "Waterfall Cavern" is the game's own area name (pause menu, S1 at 200 s); "stone corridor", "first
tunnels", "open stretch", "cave by the waterfall" are **Unofficial** labels read from the screenshots every 5 s (not
marked live). Captures (one frame each, `E:\Claude\Project Ringsmith\captures\gs\er354\`):
`gs_20261204_214812_0` (H2 45 s, cave first tunnels, 30 FPS), `gs_20261204_214917_1` (H2 110 s, waterfall, 40),
`gs_20261204_214938_2` (H2 130 s, cave by the waterfall, 30), `gs_20261204_215440_0` and `_215458_1` (H3, beach, the
same frame twice: equal op counts and bytes), `gs_20261204_214520_0` (H1, soft-float save room; not a dip spot).

### 49.2 The table (means over each stretch; per-frame ms = per-second CPU ms over the FPS)

| Area / spot | Software FPS (game / GS ms per frame) | Hardware FPS (game / GS ms per frame; GPU busy) | Binding worker | Card |
|---|---|---|---|---|
| save room | 59.3 (11.3 / 4.5) | 60 (ER-347 L2; H2 / H3 60) | none | - |
| stone corridor | **39.2** (11.7 / **18.6**) | 56.7 (12.1 / 7.1; 19-31%) | SW: GS thread (software raster). HW: near the line (game 12 ms) | SW: none (use Hardware). HW: game thread |
| Waterfall Cavern, dark first chamber / first tunnels | **31.3** (15.7 / 14.1) | **28.8** (**17.0** / 12.8; 18-29%) | HW: game thread over 16.7 ms. SW: both near 16 ms | ER-273, ER-254, new game-thread profile |
| Waterfall Cavern, open stretch | 58.3 (8.1 / 13.5) | 49.5 (13.1 / 5.0; 19-31%) | HW: game thread, some frames over the line | the same |
| Waterfall Cavern, tunnels | **30.2** (17.5 / 17.9) | **30.0** (**18.9** / 14.3; 25-35%) | HW: game thread. SW: game and GS threads both over 16.7 ms | game thread; then ER-316 (GS host 14.3 ms is next) |
| the waterfall | **13.3** (14.7 / **70.6**) | 39.5-46.2 (14.4-14.6 / 7.5-9.9; 22-35%) | SW: GS thread (raster, water). HW: game thread at 14.5 ms with VBlank alternation | SW: none. HW: game thread |
| cave by the waterfall | **32.7** (15.2 / 14.8) | **24.8-28.8** (**16.9-19.6** / 11.0-12.6; 17-28%) | HW: game thread | game thread |
| the beach, sea views | **29.0** (14.4 / **32.5**) | **38.3** (15.0 / **17.3**; 22-32%) | SW: GS thread (raster, water). HW: GS-thread host and game thread both near or over 16.7 ms | ER-316 and the game thread |
| the beach, sand / cliffs and shore | 36.8 (13.9 / 20.9) | **36.4** (15.1 / **17.8**; 22-31%) | as above | ER-316 and the game thread |

Hardware GPU split at the dips (command profile, per frame): HF tile raster 4-8.6 ms, CLUT loads 0.3-1.5, copies
into the pass buffer 0.5-1.7, uploads 0-0.2, pass_aux / defer 0.1-0.3, readback 0.1-0.3; total about 10-12 ms in a
33 ms frame. The water views carry the most primitives (beach 1.5-1.9 M draws per 2 s, 22,000-28,000 per frame;
cave tunnels about 15,000; waterfall 14,000-15,000 CLUT loads per 2 s, about 180 per frame against about 100 in the
tunnels; beach uploads 5-7 per frame against 1 in the cave).

Reading (**Unconfirmed**): per-frame CPU time is the cause. The game thread's per-frame ms rises with the scene's
primitive count (VU1 vertex work; ER-272: VU1 translated compute 73-82% of the game thread) and the GS-thread host's
with the primitives and passes it records. Not measured: whether the game thread also waits inside its frame on the GS
thread (a FINISH / readback sync), which would make the two partly serial; the counters give CPU time, not waits.

### 49.3 Levers ranked by how many dipping spots each covers (Hardware first; estimates Unconfirmed)

| Rank | Lever | Hardware dip spots covered (of 7) | What 60 needs there (estimate) |
|---|---|---|---|
| 1 | **Game thread per frame** (ER-273 XGKICK / ring path, est. -1 to -2 ms; ER-254 LTCG; a game-thread profile of these spots first, new) | 7 (every cave spot, the waterfall, the beach) | the game thread from 17-20 ms to about 14 ms per frame in the cave (-20 to -30%); 15 to about 14 at the beach. ER-273 alone is not enough (Unconfirmed) |
| 2 | **GS-thread host** (ER-316) | 2 binding (beach), 1 next in line (cave tunnels 14.3 ms) | the GS thread from about 17.5 to about 14 ms per frame at the beach (-20%) |
| 3 | GPU (ER-348 HF register pressure, ER-346 glyph passes) | 0 (GPU 17-35% busy at every dip) | nothing for these spots; keeps the margin (ER-346 is Status Detail's) |
| - | ER-295 stutter, ER-332 cutscene | not on this route (no first-compile stutter seen with the pipeline cache; no cutscene played) | - |
| SW | Software GS raster (no card) | all Software dips (corridor 39, waterfall 13, beach 29-37) | the software raster would need 2-4x on the water views; Hardware is the answer there |

### 49.4 Findings beside the table

- **Hardware without HF arithmetic is unplayable**: `PS2X_GS_HW_ARITH` unset gives the soft-float raster
  (`tile raster arithmetic: sf`), 2.9 FPS in the save room with the GPU 99% busy (H1). Since Software / Hardware is a
  player setting (LuciDin, 4 Dec), Hardware must carry HF as its default or the launcher (ER-345) must set it.
- Software's presenter drops with the GS thread (S1 waterfall: latch / pres 24-31 per second while the GS thread is
  97% busy); Hardware's stays at 60 except when frames fall below 30.
- Guest VBlanks stayed at 60 in S1, H2, H3 (46-47 only in H1, where the GPU was saturated).

### 49.5 Files

- Recomp: this section.
- Outside git, `C:\rs\recomp\work_er354`: `logs\live\` (S1, H1, H2, H3: stderr, stdout, `_fps.txt`), `shots\`,
  `S1_sheet.png`, `H2_sheet.png`, `H3_sheet.png`, `scripts\` (`watchdog.ps1`, `timeline.py`: profile windows beside the
  FPS seconds, `spots.py`: per-spot means, `spike49.md`, the docs scripts), `pipecache.bin`, `watchdog.txt`.
- `game_build`: untouched (patch 38, Software default, title on, log off).

### 49.6 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: per-frame CPU over 16.7 ms as the cause of the 30 lock; the game thread waiting on the GS thread
  inside a frame (not measured); the estimates of what 60 needs; ER-273's share.
- **Not verified**: LuciDin's own marks of the dips (spots read from 5 s screenshots and the log); the beach in
  Hardware with a long walk (H3 had about 25 s there); the rest of the game beyond the beach; the cutscenes.
- **Unofficial**: the spot labels other than "Waterfall Cavern"; "30 lock".

## 50. ER-357: the game thread at the Hardware dip spots (ER-354 follow-up a) (Sat 5 Dec 2026)

Written by ER-357 (Opus 5.5, medium, Ultracode off), Sat 5 Dec 2026, 14:53 to about 15:50 Eastern; LuciDin drove the
live runs (15:14 and 15:21). Question (handoff ER-357): ER-354 found the Hardware dips CPU-bound (the game thread
15-20 ms per frame); where do those milliseconds go (recompiled code, VU1, XGKICK, the ring, waits), and does the game
thread wait on the GS thread or the GPU inside a frame? Then re-estimate ER-273 (XGKICK) and ER-254 (LTCG) against it.
No code change beyond temporary counters, removed after; `game_build` rebuilt as shipped.

**Short answer: the game thread's own work binds at every Hardware dip.** Waits inside the frame are small: the
StoreImage readback costs 0.3-2.2 ms per frame, and almost all of that is the Hardware backend waiting for the GPU's
copy (the drain that waits for the GS thread is 0.04-0.4 ms); ring-full and lag waits are 0. ER-354's reading
(per-frame CPU over 16.7 ms locks the frame to 30) is now measured: at 30 FPS the game thread is busy 17-21 ms and idle
for the rest of the 33 ms. Of the busy time, **VU1 is about 60%** (generated code 40%, the XGKICK path 16-23%, the
pipeline flush 3%), **VIF1 about 10%** (one function, `PS2Memory::processVIF1Data`), and **the EE side plus the IOP
20-30% in the cave** (no single large function). The beach is bound on both sides: the game thread 24 ms, and the
GS thread 25 ms of CPU per frame, over half of it the Hardware renderer's host binning (`submitTile`) and its
soft-float triangle set-up. Two cheap exact fixes turned up in the XGKICK path: a byte-by-byte copy with a modulo per
byte, and a 64 KiB clear at every MSCAL.

### 50.1 Method

- **Build.** `game_build` as shipped (patches 1-38, Recomp 7818945), plus ER-272's temporary counters re-made
  (`C:\rs\recomp\work_er357\scripts\er357_stats.h`, inserted and removed by `er357_diag.py`, a copy of ER-347's), with
  one more counter: `si_be_ms`, the backend half of the StoreImage readback (`GS::consumeLocalToHostBytes` after its
  drain: in Hardware, `GSGpuBackend::ConsumeLocalToHostBytes` closes the pass and waits for the GPU's local-to-host copy
  on the game thread, `finishL2h`). Removed after: the four touched sources match their MD5s from before, the rebuilt
  exe holds no `ER272D` / `si_be_ms` string (its bytes differ from the earlier exe by link time stamp and PDB id only).
- **Counters** (once per 60 VBlanks, `PS2X_ER272_STATS=1`): game frames, game-thread busy ms per frame = (wall - time
  in `EeScheduler::waitForEvent`) / frames, the StoreImage drain and backend halves, ring space / lag waits, VU1 host
  time per run, the game / GS threads' CPU time (`GetThreadTimes`, 15.6 ms steps).
- **Sampler** (ER-104's `er104_sampler`, 250 Hz, GameThread and GsThread, 5 s windows) in a second run of the same route
  (a stack walk suspends the thread, so FPS in that run are not valid; shares are).
- **Combining** (`er357_table.py`, from ER-272's `er272_table.py`): counter medians from the unsampled run R1 per spot;
  the busy time less the measured waits split by R2's sample shares in the same spot (categories by the innermost named
  frame; heap calls counted for their caller); the GS thread's CPU ms split by its non-sleep shares. Check: the sampler's
  VU1 parts (generated code + flush + XGKICK path) against R1's VU1 counter agree within 2-8% at every spot
  (tunnels 12.3 / 12.1 ms, waterfall 15.8 / 14.7, beach 18.0 / 17.0).
- **Runs** (card 2 = `p.ps2`, save 2; Hardware, `PS2X_GS_HW_ARITH=hf`; console hidden, muted, window on the secondary
  monitor, pad on; LuciDin standing about 20 s at each spot; run tables per handoff item 7). Script
  `work_er357\scripts\run_er357.ps1` (ER-347's `run_live.ps1` plus `-Sample`). GPU watchdog
  (`work_er357\scripts\watchdog.ps1`, ER-354's with the sampler on its kill list; proven first on a planted
  `VK_ERROR_DEVICE_LOST` line, caught in 5 s) ran for both runs: no driver event, no `DEVICE_LOST`.

| Run | Start | Kind | Route | Result |
|---|---|---|---|---|
| R1 | 15:14 | counters | save room, stone corridor, Waterfall Cavern (first tunnels, open stretch, tunnels, the pool, the waterfall close up, tunnels back), the beach (sea view, cliffs) | 347 counter lines; closed by LuciDin at about 350 s |
| R2 | 15:21 | counters + sampler | the same | 221,686 samples over 95 windows (474 s) |

Spot labels other than "Waterfall Cavern" are **Unofficial**, read from 5 s screenshots (contact sheets
`work_er357\R1_sheet_*.png`, `R2_sheet_*.png`). The waterfall here is a close-up view (24 FPS) heavier than ER-354's
waterfall view (40-46 FPS); "the pool" is the cave beside the waterfall, most likely ER-354's "cave by the waterfall".

### 50.2 The split per frame (ms per game frame; Hardware HF; medians)

Game thread (busy = its own work + the waits; idle = waiting for the next VBlank):

| Spot | FPS | Game busy | VU1 generated code | VU1 pipeline flush | XGKICK / GIF / ring write | VIF1 / DMA | EE code | EE memory | IOP | scheduler, HLE, heap, other | Wait: StoreImage drain | Wait: StoreImage GPU | Wait: ring | Idle |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| save room | 59.9 | **8.0** | 2.1 | 0.1 | 0.8 | 0.6 | 0.8 | 0.3 | 0.7 | 0.5 | 0.10 | 2.05 | 0 | 8.7 |
| stone corridor | 59.9 | **13.0** | 5.4 | 0.4 | 2.3 | 1.3 | 0.9 | 0.9 | 0.7 | 0.8 | 0.06 | 0.55 | 0 | 3.8 |
| Waterfall Cavern, dark first tunnels | 30.0 | **17.7** | 7.1 | 0.5 | 2.8 | 1.8 | 1.5 | 1.4 | 1.1 | 1.0 | 0.04 | 0.78 | 0 | 15.6 |
| Waterfall Cavern, tunnels | 30.0 | **20.8** | 8.4 | 0.7 | 3.2 | 2.3 | 1.9 | 1.6 | 1.6 | 1.2 | 0.05 | 0.29 | 0 | 12.6 |
| Waterfall Cavern, the pool | 33.0 | **17.4** | 6.8 | 0.6 | 3.2 | 1.8 | 1.2 | 1.0 | 1.2 | 0.9 | 0.08 | 1.01 | 0 | 12.9 |
| the waterfall, close up | 24.0 | **26.3** | 10.4 | 0.8 | 4.6 | 2.6 | 1.8 | 1.7 | 1.2 | 1.6 | 0.12 | 2.20 | 0 | 15.4 |
| Waterfall Cavern, tunnels on the way back | 31.0 | **17.2** | 7.4 | 0.6 | 2.9 | 1.8 | 1.2 | 1.0 | 1.1 | 1.0 | 0.07 | 0.54 | 0 | 14.5 |
| the beach, sea view | 27.1 | **24.3** | 11.5 | 0.8 | 5.7 | 2.9 | 0.4 | 1.1 | 0.3 | 1.2 | 0.38 | 0.40 | 0 | 14.0 |
| the beach, cliffs and sand | 58.9 | **14.2** | 6.7 | 0.4 | 2.6 | 1.8 | 0.3 | 0.7 | 0.2 | 0.8 | 0.05 | 0.84 | 0 | 2.9 |

GS thread (CPU ms per frame, split by its non-sleep samples; GPU waits on this thread are under 1% of its samples):

| Spot | GS thread CPU | Tile binning (`submitTile`) | Triangle set-up (soft float) | Pass close / staging (`flushPass`, `stage`) | Record / page tracker | Vulkan submit / driver | Presenter snapshot | Other |
|---|---|---|---|---|---|---|---|---|
| save room | 2.3 | 0.5 | 0.4 | 0.6 | 0.3 | 0.4 | 0.2 | 0.1 |
| stone corridor | 10.5 | 4.1 | 2.0 | 2.0 | 0.6 | 1.3 | 0.2 | 0.3 |
| dark first tunnels | 12.5 | 6.0 | 2.9 | 1.4 | 0.6 | 0.8 | 0.2 | 0.5 |
| tunnels | **16.1** | 7.6 | 3.5 | 2.0 | 0.9 | 1.3 | 0.3 | 0.5 |
| the pool | 9.9 | 5.0 | 1.7 | 1.8 | 0.4 | 0.6 | 0.1 | 0.4 |
| the waterfall, close up | 11.7 | 2.0 | 0.9 | 3.1 | 0.7 | 4.0 | 0.5 | 0.4 |
| tunnels on the way back | 9.6 | 3.8 | 1.9 | 1.4 | 0.5 | 1.5 | 0.2 | 0.4 |
| the beach, sea view | **25.1** | 13.1 | 5.6 | 2.5 | 1.4 | 1.5 | 0.3 | 0.8 |
| the beach, cliffs and sand | 3.5 | 0.5 | 0.1 | 0.5 | 0.4 | 1.5 | 0.2 | 0.3 |

Reading it:

- **Waits on the GS thread are not the cause.** The drain half of the readback is 0.04-0.4 ms, ring waits are 0. The
  GPU half (the game thread waits on `VkHost::wait` for the GPU's copy of the 128 read-back bytes, after the frame's
  raster up to that point) is 0.3-2.2 ms; it is largest at the waterfall (2.2) and in the save room (2.0, where the
  frame fits anyway). It is a real, exact sync point; a lever only if the GPU's raster before it can finish sooner.
- **VU1 generated code** (`vu1gen_1000::runT<1>` itself, with the fast-path helpers inlined) is the single largest
  block: 7-11.5 ms at the dips, 40-47% of busy.
- **The XGKICK path is larger than ER-272 measured** (2.8-5.7 ms, 16-23% of busy; ER-272 had 1.9-3.4, before ER-260
  made the VU1 code around it 2-3x faster). Within it: `VU1Interpreter::progressXgkick` 51%, `GifArbiter::submit` 11%,
  the ring `Worker::commit` 9%, the GS frontend (`writeRegisterPacked`, `vertexKick`, `buildDrawBatch`,
  `processGIFPacket`) 14%, `GifArbiter::drain` 4%, `noteMxcsrAndTick` 3%.
  - `progressXgkick` (called once per VU cycle by the generated code) copies each 16-byte qword **byte by byte with a
    `%` per byte** (16 integer divisions per qword) into the packet buffer. The same bytes in the same order with one
    wrap test per qword (or a 16-byte copy when the qword does not wrap) is an exact change.
  - **`VU1Interpreter::resetScheduler` clears the 64 KiB packet buffer at every MSCAL** (`m_xgkick = {}`: a temporary
    with `packet{}` zeroed, then copied; the samples show `memset` / `memmove` under it): about 0.3 ms per frame at the
    dips. ER-104 removed the same clear from `startXgkick` with proof (no XGKICK submits bytes it did not write); the
    same reasoning covers this one.
- **VIF1** is 1.8-2.9 ms, 94% of it in `PS2Memory::processVIF1Data` itself (unpack and data writes).
- **The EE side and the IOP** are 4.0-5.7 ms in the cave (recompiled code 1.2-1.9, EE memory access 1.0-1.7, IOP
  1.1-1.6, scheduler / HLE 0.3-0.6), much less at the beach (1.0-2.2). The top EE functions are each under 0.3 ms
  (`func_00109FD8` 10% of the EE code, `func_00104D48`, `func_001D7658`, `func_001D76D0`, `func_00122FD8` about 5%
  each; address names, roles not read). IOP: `IopKernel::beginNextReady` / `nextWakeCycle` lead.
- **The GS thread** is under the line at every cave spot (9.6-16.1 ms; the tunnels at 16.1 are next in line once the
  game thread is cut) and over it at the beach sea view (25.1 ms, 27 FPS: both threads bind there). Half of it is
  host binning into 32 x 32 tiles; the triangle set-up runs the shared kernel's soft float on the host (`gsk_triSetup`
  with `sf32_*`, 0.9-5.6 ms). That is ER-316's area.
- Counter cost: the temporary counters read the clock three times per VU1 run (about 2,000 runs per frame in the cave);
  the samples put that at about 0.2 ms per frame of R1's busy time (not subtracted above).

### 50.3 What 60 FPS needs per spot, and the levers re-estimated (estimates Unconfirmed)

A spot holds 60 when its busy time stays under about 14 ms (the corridor at 13.0 holds 59.9; the beach cliffs at 14.2
hold 58.9). Game-thread cut needed: dark first tunnels -3.7 ms, tunnels -6.8, the pool -3.4, tunnels on the way back
-3.2, the waterfall close up -12.3, the beach sea view -10.3 (and the GS thread -11 there).

| Rank | Lever | Attacks (ms per frame at the dips) | Estimate (Unconfirmed) | Effect |
|---|---|---|---|---|
| 1 | **ER-273, re-scoped: the XGKICK path, same bytes**: `progressXgkick` copying a qword at a time (one wrap test, no `%` per byte), no 64 KiB clear per MSCAL in `resetScheduler`, then fewer `GifArbiter::submit` allocations and ring copies | XGKICK path 2.8-5.7 + the clear about 0.3 | -1.5 to -3.0 ms (`progressXgkick` 3-5x faster, the clear gone, the arbiter / ring part -30%) | about half of what the first tunnels, the pool and the way back need; small and exact (replays + check mode) |
| 2 | **ER-254: LTCG for the runtime** | cross-file calls on the hot paths: the generated VU1 code calls `progressXgkick` / `flushPipelines` in another file every cycle, the recompiled EE code calls `PS2Memory` for every load and store, `processVIF1Data` | 5-10% of busy less the waits: -0.8 to -2.5 ms (ER-145 measured 6-7% on the VU1-bound game thread before the VU1 recompiler; the generated VU1 code is its own object library and already inlines its helpers) | with rank 1, the first tunnels, the pool and the way back reach about 13-14 ms (60, marginal) |
| 3 | **VIF1 unpack loops specialised per format** (new; the ER-253 pattern for `processVIF1Data`): the same writes in the same order | VIF1 1.8-2.9 | -0.7 to -1.5 ms | margin for ranks 1-2; part of the tunnels' gap |
| 4 | **VU1 generated code, the next step** (new, design first): the per-cycle calls the generated code still makes (XGKICK progress, pipeline flush, scheduler bookkeeping) moved out of the per-cycle path where the timing is known at translation time, exact | VU1 generated code 7-11.5 + flush 0.4-0.8 | 1.2-1.5x on that block: -1.5 to -4 ms | needed for the tunnels (-6.8) and, with ER-316, for the waterfall close up and the beach |
| 5 | **ER-316: the GS-thread host** (binning, the triangle set-up's soft float on the host, `flushPass`) | GS thread 16.1 (tunnels), 25.1 (beach) | binning and set-up 2x: -5 to -9 ms at the beach | the beach's GS side (-11 needed); keeps the tunnels' GS thread under the line once the game thread is cut |
| 6 | EE side / IOP hot spots | 4.0-5.7 in the cave | under 0.3 ms per function; IOP scheduling 1.1-1.6 | no card now (as ER-272) |
| - | The StoreImage GPU wait | 0.3-2.2 | an exact sync point; shrinks only if the GPU finishes the frame's earlier raster sooner | no card |

Order: rank 1 first (small, exact, every dip spot); rank 2 is a ruling plus the replays (ER-254 as written); then
rank 3. Together (sum of the low ends -3.0, high ends -7.0 ms) they bring the dark first tunnels (17.7), the pool
(17.4) and the tunnels on the way back (17.2) to about 10-15 ms (60 if the estimates hold at their middle or better),
the tunnels (20.8) to about 14-18 (30 or 60);
the waterfall close up (26.3) and the beach sea view (24.3 + GS 25.1) stay at 30 without ranks 4 and 5.

### 50.4 Files

- Recomp: this section.
- Outside git, `C:\rs\recomp\work_er357`: `scripts\` (`er357_stats.h`, `er357_diag.py` and its maker
  `make_er357_diag.py`, `run_er357.ps1` and `make_run.py`, `watchdog.ps1`, `r_table.py`, `er357_table.py`,
  `er357_split.py`, `topfn.py`, `sub.py`, `sheet.py`, `build_game.bat`, the docs scripts), `logs\live\` (R1, R2:
  stderr, stdout, `_fps.txt`, R2's samples), `shots\`, `R1_sheet_*.png`, `R2_sheet_*.png`, `split_table.md`,
  `pre_diag\`, `pre_md5.txt`, `shipped_ps2EntryRunner.exe` / `.pdb` (the exe before the counters), `build1_counters.txt`,
  `build2_final.txt`, `watchdog.txt`.
- `game_build`: as shipped (counters removed, sources at their earlier MD5s, rebuilt at about 15:32; patch 38, Software
  default, title on, log off).

### 50.5 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: every lever estimate in 50.3 (no lever was tried); the 14 ms threshold for a steady 60 (from two
  spots); the reason LTCG would help the generated code's calls.
- **Not verified**: the open stretch and the beach shore of ER-354 have no sampled window here (R1: open stretch 60 FPS,
  9 ms busy); the GS thread's share of GPU waits was read from the samples only; Software was not profiled (the card
  is Hardware's); the rebuilt as-shipped exe was not run live (its sources match the earlier checksums); spot
  boundaries were read from 5 s screenshots, not marked live.
- **Unofficial**: the spot labels other than "Waterfall Cavern"; `si_be_ms`; the category names of the split.

## 51. ER-273: the XGKICK / GIF write path, same bytes (ER-272 follow-up a, re-scoped by ER-357) (Sat 5 Dec 2026)

Written by ER-273 (Opus 5.5, medium, Ultracode off), Sat 5 Dec 2026, 15:40 to 20:18 Eastern (LuciDin away about
16:25-20:10); LuciDin drove the live runs (A 15:58, B 16:12, C 16:22). Question (handoff ER-273): make the XGKICK /
ring write path cheaper with the same bytes in the same order, as-shipped path kept behind a switch; measure the
game thread at ER-357's dip spots against ER-357's estimate of -1.5 to -3.0 ms per frame.

**Short answer: the game thread's own work drops 1.0-1.8 ms per frame at the dip spots** (live A / B in one build, the
same route, Hardware HF), every replay identical, every check 0 violations. That is the low half of the estimate:
corrected to **-1.0 to -1.8 ms** (the tunnels -1.0, the waterfall view -1.0, the beach -1.5 / -1.8). FPS moves where a
spot sat near a VBlank boundary (the beach sea view 36 -> 40); the tunnels stay at 30 (16.2 ms own work, still over
the about 14 ms a steady 60 needs, spike 50.3). Patch 39 (`er273_xgkick_path.patch`), switch `PS2X_XGKICK_PATH`
(unset or `1` = new, default; `0` = the original code; `check` = proof mode).

### 51.1 The changes (patch 39)

1. **`VU1Interpreter::progressXgkick`** (`vu/ps2_vu1_core.cpp`; ER-357: 51% of the path): each qword was 16 byte
   copies with a `%` per byte. Now one wrap test per qword: `start = (sourceAddress + copiedBytes) % size` (taken only
   when the sum reaches the size), then one 16-byte copy when `start + 16 <= size`, else the 16 bytes one by one from
   `(start + i) % size`. Byte i is `(sourceAddress + copiedBytes + i) % size` either way (same value, same order).
2. **`VU1Interpreter::resetScheduler`** (every MSCAL, `execute`): `m_xgkick = {}` built a zeroed 64 KiB temporary and
   copied it. Now the eight fields are reset and the packet buffer kept, as ER-104 did in `startXgkick`: a kick writes
   each byte before it reads (the GIF tag) or submits it (`totalBytes <= copiedBytes`). The capture / replay state and
   the recompiler's check compare the buffer only up to `copiedBytes` (`er139_vu1_capture.h`), so the kept bytes are
   never seen.
3. **`GifArbiter::submit`** (`gs/ps2_gif_arbiter.cpp`; 11%): `pkt.data.resize(n)` (a heap allocation and a zero fill)
   then `memcpy`, freed again at `drain`. Now `submit` takes a buffer from a per-thread pool and `assign`s the bytes;
   `drain` returns the buffers after the process calls, as before then `clear`. The queue, its sort, the order of the
   process calls and the bytes are unchanged; at most 64 buffers of at most 256 KiB are kept.
4. Not changed, measured: **the ring commit** (`gs/er141_gs_thread.cpp`; 9%). The live counters give about 17,700 ring
   records per game frame in the cave (530,000 a second), one per draw batch; each `commit` is one seq_cst store of the
   publish position plus a load of the worker's sleep flag (ER-231's wake handshake), about 0.2 ms per frame. There is
   no heap allocation and no copy beyond writing the record itself, so the only lever left is publishing fewer times
   (batching records), which changes ER-141 / ER-231's publish-and-wake protocol: a proof job of its own (follow-up).
   Also left: a bulk "n XGKICK cycles" member (the generated code's `xgkickCycles(n)` still calls `progressXgkick` n
   times across files); it needs a new member in `ps2_vu1.h`, which `ps2_runtime.h` includes, so all 3,610 generated
   EE files would rebuild: ER-365's design step is its place.

The switch header `runtime/er273_xgkick.h` (read once at start, prints `[er273] XGKICK path: new / new, check mode /
original`; in check mode the totals at exit) is included by `ps2_vu1_core.cpp`, `ps2_gif_arbiter.cpp` and
`er139_vu1_replay.cpp` only, so no public header changes.

### 51.2 Proofs

| Proof | Result |
|---|---|
| VU1 replays (`er139_vu1_replay`, 13 captures: ER-257's 4, ER-259's 6, ER-270's 3) with `PS2X_VU1_RECOMP=1`: new path x5, original x5 | **0 differences** in every run (state, data, packets), 13 / 13 both ways |
| The same with `PS2X_XGKICK_PATH=check` + `PS2X_SPEEDUPS=check`, generated code and interpreter (`PS2X_VU1_RECOMP` 1 and 0) | 0 differences; **0 violations** over 90,533 to 2,036,160 checks per capture (er273) and 0 (ER-104's) |
| `PS2X_VU1_RECOMP=check` (the interpreter against the generated code at every run) with the XGKICK check | 129,559 runs compared (13 captures): **0 mismatches**, 0 bookkeeping-only |
| Final build (counters removed), new path x3 | 13 / 13, 0 differences |
| GS replay matrix, the Software rows (CPU only, no Vulkan device): 43 captures x `PS2X_GS_THREAD` 0 / 1 / check, defaults | 129 replays: **111 of 111 with an ER-324 reference identical** (end-VRAM SHA-256 and presented-frames digest), the 6 newer ER-354 captures equal across thread modes, check mode 0 mismatches |
| Live check run C (`PS2X_XGKICK_PATH=check`, Hardware HF, about 300 s: save room, corridor, Waterfall Cavern) | **no violation line** (each prints when it happens); the exit total did not print because the run script's timer killed the game |

The GS replay does not run any changed code (it feeds GS packets to the frontend directly; no VU1, no arbiter), so
the Hardware half of the matrix was not run: it could not differ (the GPU stayed idle for the proofs). One GPU job
ran at a time (the three live runs, one by one); the watchdog (`work_er273\scripts\watchdog.ps1`, ER-357's with
`er142_gs_replay` added to its kill list) was proven first on a planted `VK_ERROR_DEVICE_LOST` line (caught in 3.4 s)
and ran for all three: no driver event, no `DEVICE_LOST`.

### 51.3 Live A / B (ms per game frame; Hardware HF; ER-357's temporary counters, removed after)

Runs A (`PS2X_XGKICK_PATH=1`) and B (`=0`) in one counters build, card 2 = `p.ps2`, save 2, LuciDin walking ER-357's
route (window on the secondary monitor, muted, console hidden). Spots matched by screenshot and by VU1 runs per frame
(the same view gives the same count); own work = busy less the StoreImage drain and GPU wait; VU1 host = time inside
the VU1 runs, which includes the XGKICK, arbiter, GS frontend and ring calls a run makes. Medians of the one-second
lines (n = seconds in the spot, A / B).

| Spot | VU1 runs / frame A / B | FPS A / B | Game busy A / B | Own work A / B | Own work A - B | VU1 host A / B | VU1 host A - B | n |
|---|---|---|---|---|---|---|---|---|
| save room | 640 / 640 | 60 / 60 | 9.0 / 6.3 | 5.6 / 5.8 | -0.3 | 2.7 / 3.0 | -0.3 | 5 / 13 |
| Waterfall Cavern, dark first tunnels | 2043 / 2043 | 31 / 30 | 16.9 / 17.6 | 16.2 / 17.3 | **-1.0** | 9.2 / 10.0 | -0.8 | 14 / 8 |
| Waterfall Cavern, waterfall view | 1853 / 1744 | 40 / 41 | 15.6 / 15.9 | 13.6 / 14.6 | **-1.0** | 8.1 / 9.1 | -1.0 | 14 / 13 |
| the beach, sea view | 1902 / 1902 | 40 / 36 | 16.4 / 17.4 | 14.2 / 15.7 | **-1.5** | 9.9 / 11.3 | -1.4 | 18 / 13 |
| the beach, cliffs and sand | 1445 / 1445 | 60 / 59 | 12.9 / 14.0 | 11.4 / 13.2 | **-1.8** | 7.9 / 9.3 | -1.4 | 40 / 13 |

VU1 host time per run: 4.4-5.5 us (A) against 4.9-6.5 us (B), 8-17% less. Offline the VU1 replays (which leave out
the arbiter and the GS) ran 8-10% faster per pass (e.g. 99.2 -> 90.4 ms for 10 frames of 1,902 runs).

Also seen in run B (not part of the A / B): **a heavy spot by the brick doorway on the tunnels' way back** (B
168-182 s): busy 32-34 ms, 20-27 FPS, VU1 host 22 ms per frame at about 2,800 runs, so each run did about twice the
tunnels' work. LuciDin's reading (20:15): enemies sit in a cave nearby in that direction; many complex models in view
(or in range) would explain it, and the water views are heavy for the same kind of reason (ER-354: 22,000-28,000
primitives per frame, not texture animation). Unconfirmed; a follow-up survey. The green lines at the beach in run A
(145 s) are the Wind Cutter spell (LuciDin).

### 51.4 Files

- Recomp: `patches/er273_xgkick_path.patch` (patch 39, after 38, SHA-1 f27e486c; a plain `diff -ruN` with CRLF lines;
  applied with `patch -p1 --binary` to the before tree it reproduces the after tree byte for byte), its row in
  `patches/README.md`, this section.
- `game_build`: the four files of patch 39 (`include/runtime/er273_xgkick.h` new, `src/lib/vu/ps2_vu1_core.cpp`,
  `src/lib/gs/ps2_gif_arbiter.cpp`, `tools/er139_vu1_replay.cpp`); exe rebuilt as shipped plus patch 39 (counters
  removed: the four counter files match their pre-counter MD5s, no `ER272D` / `si_be_ms` string in the exe).
- Outside git, `C:\rs\recomp\work_er273`: `scripts\` (`edit_vu1.py`, `edit_arbiter.py`, `fix_replay.py`,
  `make_patch.py`, `replay_vu1.sh`, `matrix_sw.sh`, `cmp_matrix.py`, `er273_diag.py`, `run_er273.ps1`, `watchdog.ps1`,
  `r_table.py`, `ab_table.py`, `sheet.ps1`, `build_replay.bat`, `inspect.py`, the docs scripts), `pre\` (sources
  before), `pre_diag\`, `a\` / `b\` / `applytest1\`, `bin\` (replay exes before / after / final, the shipped exe before),
  `logs\` (builds, replays, matrix, live A / B / C), `shots\`, `A_sheet.png`, `B_sheet.png`, `ab_table.md`,
  `matrix_sw.txt`, `watchdog.txt`.

### 51.5 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: the per-spot A - B figures rest on one run each with LuciDin's camera (views matched by screenshot
  and VU1 run counts, not exactly); the ring batching estimate (about 0.2 ms); the enemy / model reading of the
  doorway spot.
- **Not verified**: the arbiter check's live total (run C was killed by the timer; no violation line printed);
  the Hardware half of the GS replay matrix (no changed code on that path); Software live; the waterfall close up of
  ER-357 (not on this route); the final exe was not run live (its sources are the A / B build's minus the counters).
- **Unofficial**: the spot labels other than "Waterfall Cavern"; "own work".

## 52. ER-358: Hardware becomes the default renderer, with HF as its default arithmetic (ER-354 follow-up b, widened by DISP-10) (Sun 6 Dec 2026)

Written by ER-358 (Opus 5.5, medium, Ultracode off), Sun 6 Dec 2026, 00:12 to 01:40 and 06:37 to 07:02 Eastern
(paused 01:40-06:37 on LuciDin's word); LuciDin drove the live run (L1, 06:57:51). Question (handoff ER-358; LuciDin's
decisions "Hardware is the default renderer", Sat 5 Dec 2026, and "Rendering mode and internal resolution are
settings, not EX", Fri 4 Dec 2026): with no `PS2X_GS_RENDERER` the port runs Hardware with `hf`; Software and `sf` stay
selectable; ER-280's fallback stays and is logged; the title bar and the start-up log name renderer and arithmetic.

**Short answer: done.** With nothing set the game logs `[er277] renderer: hardware (default), tile raster arithmetic hf`
and its title reads `Eternal Ring | Hardware (HF) | 60 FPS (VBlank 60)` (live L1, save room, median 59.9 FPS). Patch 40
(`er358_hw_default.patch`). No change to what any renderer draws: matrix and fuzz 0 differences.

### 52.1 The change (patch 40)

| Where | What |
|---|---|
| `gs_gpu_backend.h` / `.cpp` | `er277::setDefaultRenderer` (a process default, Software until set); `rendererFromEnv(std::string *source)`: `hardware` / `Hardware` / `hw`, `software` / `Software` / `sw`, unset = the default, any other value = the default with " not known: the default" in the source text (before: every other value was Software). `PS2X_GS_HW_ARITH`: unset or `hf` = hf, `sf` = soft float, another value = hf with a note (before: only `hf` gave hf). The hf fallbacks (no float controls, hardware-float self-test difference) are unchanged and still log, now as `[er281] arithmetic hf (<source>): ...; soft float`. The `[er281] tile raster arithmetic:` line ends with its source (`default`, `PS2X_GS_HW_ARITH=sf`, ...). `createHardwareBackend(log, why, bool *arithHf)` reports the arithmetic chosen. ER-280's device-loss switch tells the title (`Software (fallback)`) |
| `ps2_runtime.cpp` | `PS2Runtime::syncCoreSubsystems` sets Hardware as the default just before `GS::init` (only with `PS2X_GS_HARDWARE`). Only the game comes here: `er142_gs_replay` and `er276_gs_fuzz` keep Software as their default, so a tool run with nothing set starts no GPU work and Software stays the reference the proofs run against (a choice of this card, not asked: see 52.5) |
| `gs_frontend.cpp` | the renderer is decided once per process in every case and always printed: `[er277] renderer: hardware (<source>), tile raster arithmetic hf|sf`, `[er277] renderer: software (<source>)`, or `[er277] renderer: software (<source>; the Hardware renderer did not start: <why>)` (title `Software (fallback)`). Every earlier grep for `renderer: hardware` / `renderer: software` still matches |
| `er347_fps.h` / `.cpp` | the title's renderer is a `RendererNote`: `Software`, `Hardware (SF)`, `Hardware (HF)`, `Software (fallback)` |

README (renderer settings table) and `tools/recomp/run_live.ps1` (header: no `-Renderer` = Hardware, no `-Arith` = hf;
`-Renderer software`, `-Arith sf`) updated. No `.bat` file set or assumed a renderer.

### 52.2 Proofs

| Check | Result |
|---|---|
| CPU: `er142_gs_replay`, nothing set / `software` / `banana` | `software (default)`, `software (PS2X_GS_RENDERER=software)`, `software (PS2X_GS_RENDERER=banana not known: the default)`; all = live |
| CPU: dry runs (`PS2X_GS_HW_DRYRUN`), Hardware with arith unset / `sf` / `hf` / `xx` | `hf (...; default)`, `sf (soft float; PS2X_GS_HW_ARITH=sf)`, `hf (...; PS2X_GS_HW_ARITH=hf)`, `hf (...; PS2X_GS_HW_ARITH=xx not known: the default)` |
| CPU: game, `-Renderer software`, 30 s | `[er277] renderer: software (PS2X_GS_RENDERER=software)`, title `Software` |
| CPU: game, nothing set, dry run, 20 s | `[er277] renderer: hardware (default), tile raster arithmetic hf`, title `Hardware (HF)` |
| GPU: replay, Hardware, arith unset / `sf` | both = Software's end VRAM and presented frames |
| GPU: forced self-test failure (`PS2X_GS_HW_FORCE_SELFTEST_FAIL=1`) | `renderer: software (PS2X_GS_RENDERER=hardware; the Hardware renderer did not start: the start-up self-test found a difference)` |
| GPU: forced device loss in a replay (`PS2X_GS_HW_FORCE_LOST=3`) | ER-280's line `... falling back to Software from here (renderer: software) ...` (end VRAM not exact, as ER-280 documents) |
| GPU: forced device loss in the game (`-ForceLost 600`, 40 s, nothing else set) | the loss within 5 s, ER-280's line, title `Software (fallback)` from then on |
| GPU: capped replay matrix (`scripts/gpu_checks.sh matrix`, 06:38-06:41, `gpu_matrix.txt`): 43 captures x Software / Hardware nothing-set-arith / Hardware `sf`, GS thread 1, flip 1, exact 1 | **43 / 43 equal** to Software (end VRAM SHA-256 and presented frames) for both Hardware settings; 129 / 129 on the renderer asked; latch mismatches only ER-274's known capture (1, on every renderer) |
| GPU: capped fuzz (`er276_gs_fuzz --hw --xfer`, 06:42-06:44, seeds 861-865: three with `PS2X_GS_HW_ARITH` unset, one `hf`, one `sf`; `--clut --runs 40 --mx game`, `--stack 40`, `--clut --big --spread`, `--clut --mx game`) | **12,000 steps**, 7,070 primitives, 3,627 CLUT loads, 190 TEXFLUSH, 1,539 transfers / clears / writes, 1,724,683 pixel-primitive pairs drawn in HF, **0 differences**; the three unset runs logged `hf (...; default)` |

The matrix was first started at 01:38 and stopped at 01:40 on LuciDin's word (51 replays, 17 / 17 equal; it had been
estimated at 13 min by mistake, 4 min is right); the full run is the one above.

### 52.3 Live L1 (LuciDin drove, 06:57:51, window closed at 70 s)

`tools/recomp/run_live.ps1 -Work C:\rs\recomp\work_er358 -Tag L1 -Pad -Mc1 C:\rs\captures\cards\p.ps2` (no `-Renderer`,
no `-Arith`): `[er277] renderer: hardware (default), tile raster arithmetic hf`; the title read
`Eternal Ring | Hardware (HF) | 60 FPS (VBlank 60)` in the save room (screenshot at 60 s); 63 `[fps]` lines, frames
median 59.9 (the save room was 2.9 FPS under soft float in ER-354's H1); no `DEVICE_LOST`, no fallback.

### 52.4 GPU safety

Watchdog `C:\rs\recomp\work_er358\scripts\watchdog.ps1` (ER-324's, kill list: the replay, the fuzzer, the game,
`gpu_checks` / `fuzz_campaign` / `run_one` bash scripts and the `run_check.ps1` / `run_live.ps1` PowerShell scripts),
proven by a planted `VK_ERROR_DEVICE_LOST` line (01:37:29, and again 06:37:53, the armed instance itself) and re-armed;
every GPU job checked it alive first; forced-loss logs kept outside its folders. One GPU job at a time; no value sizes
a GPU dispatch in this card's scripts; no bash built-in names. 0 `nvlddmkm` events on 6 Dec, 0 real `DEVICE_LOST`,
the watchdog never fired on its own; stopped 06:59.

### 52.5 Files

| Path | What |
|---|---|
| `patches/er358_hw_default.patch` | patch 40, SHA-1 550d20b8 (apply test: a/ + patch = game_build byte for byte) |
| `C:\rs\recomp\work_er358\scripts\` | `edit_defaults.py` (the code edit), `make_patch.py`, `build.bat`, `run_check.ps1` (run_live.ps1 + `-DryRun`, `-ForceFail`, the title each step), `gpu_checks.sh`, `fuzz_campaign.sh`, `watchdog.ps1`, `docs_*.py` |
| `C:\rs\recomp\work_er358\` | `gpu_start.txt`, `gpu_lost.txt`, `gpu_matrix.txt` (+ `_partial`), `fuzz_campaign.txt`, `logs\`, `forced\`, `forced_live\`, `shots\` (not in git) |

### 52.6 Not verified / Unconfirmed / Unofficial

- **Choice made without asking**: the offline tools keep Software as their default (so they never start GPU work
  unasked); the brief speaks of the port. One call (`er277::setDefaultRenderer`) changes it if LuciDin wants otherwise.
- **Not verified**: a machine without Vulkan 1.3 or without the float controls (the code paths are ER-277's / ER-281's,
  unchanged, now reached with nothing set); Fullscreen / Borderless (no title bar there, by patch 38's design); the
  pause-menu row of L1 (LuciDin said "done" with nothing odd; no screenshot shows it); the matrix's other thread / flip /
  exact settings (unchanged renderer code: ER-324's 481 / 481 stands).
- **Unofficial**: the switch values `sw`, `banana`, `xx` are test inputs; the source texts in the start-up line.

## 53. ER-364: VIF1 unpack loops specialised per format, the same writes (ER-357 follow-up c) (Sun 6 Dec 2026)

Written by ER-364 (Opus 5.5, medium, Ultracode off), Sun 6 Dec 2026, 07:06-07:22, 16:17-16:30 and 19:36-20:00 Eastern
(paused on LuciDin's word in between); LuciDin drove the live runs (C2 16:25, A 19:36, B 19:43). Question (handoff
ER-364): make `PS2Memory::processVIF1Data`'s UNPACK cheaper with the same writes, the original kept behind a switch, and
measure the game thread against ER-357's estimate of -0.7 to -1.5 ms per frame.

**Short answer: the game thread's own work drops 1.4-1.9 ms per frame in play** (0.5 in the save room), more than the
estimate, which is corrected to that. Unpacking falls from 1.3-2.0 ms to about 0.2 ms per frame. Waterfall Cavern's
dark first tunnels go from 36 to 59 FPS and the waterfall view from 42 to 60; the beach sea view 40 to 44, where the
GS thread now binds. Live check mode: 22.6 M unpacks, 0 mismatches. Patch 41 (`er364_vif1_unpack.patch`), switch
`PS2X_VIF1_UNPACK` (unset or `1` = new, default; `0` = the original loop; `check` = proof mode).

### 53.1 The change (patch 41)

- The original per-vector loop is moved, its body unchanged, into `er364UnpackOriginal`. It decided the format, sign
  extension, mask and mode again for every vector and divided twice by WL.
- `er364UnpackLoop<VL, VN, MASK, MODE, ZX, BLOCKS>`: one loop per format (S / V2 / V3 / V4 at 32, 16 and 8 bits, V4-5),
  mask bit, STMOD mode, sign extension and CL >= WL or not, picked once per UNPACK. The cycle position is stepped
  instead of divided; each vector is stored once as 16 bytes; ROW is updated in the same field order.
- The port's existing choices are kept as they are (for example V2 / V3 keep the old upper lanes, and mode 1 / 2 adds ROW to them).
  The formats the original does not decode (vl 3 with vn 0-2) still run the original loop. The original's destination
  bounds test is left out: it cannot fire with 16 KiB of VU1 data memory (a `static_assert` guards that).
- Check mode runs the original, puts the state back, runs the new loop and compares all 16 KiB of VU1 data memory and
  every VIF1 register, at every UNPACK (finer than per packet). The new result stays.
- `runtime/er364_vif1_unpack.h` (the switch) is included only by `ps2_vif1_interpreter.cpp` and the test, so the 3,610
  generated EE files do not rebuild. New tool `er364_vif1_test` (CMake target, not built by default).

### 53.2 Proofs

| Proof | Result |
|---|---|
| `er364_vif1_test`: random VIF1 streams (all 32 UNPACK opcodes, any CL / WL, all modes, masks, TOPS, cut packets) through the original, the new loops and check mode; 9 seeds x 40,000 packets | **2.80 M unpacks compared, 0 mismatches** |
| A planted bug (signed 8-bit read as unsigned) | caught at once |
| Live check run C2 (Hardware HF; save room, corridor, Waterfall Cavern; 240 s) | check mode on for **22.6 M unpacks (595 M vectors), no mismatch line** (each prints when it happens; the exit total did not print) |
| VU1 replays, 13 captures | 0 differences |
| GS replay matrix, the Software rows (43 captures x `PS2X_GS_THREAD` 0 / 1 / check) | 129 / 129 equal to ER-273's, 111 / 111 to ER-324's references |

Neither replay tool calls the VIF1 code, so those two only show that nothing else changed; the Hardware half of the
matrix was not run for the same reason. The proofs of the unpack itself are the random test and the live check.

Offline, per vector: about 17 ns before, 1.4-1.9 ns after, on every format timed (9-13x).

### 53.3 Live A / B (ms per game frame; Hardware HF; temporary counters, removed after)

A = new loops, B = original, one counters build, card 2 = `p.ps2`, save 2. Seconds are matched by the scene itself:
the same VU1 runs and vectors per frame in both runs (the views also agree by screenshot). Own work = busy less the
StoreImage and ring waits. Medians.

| Spot | VU1 runs, vectors per frame | FPS A / B | Game busy A / B | Own work A / B | Own work A - B | Unpack A / B | Seconds A / B |
|---|---|---|---|---|---|---|---|
| save room | 640, 33,696 | 60 / 60 | 5.6 / 9.1 | 4.67 / 5.21 | **-0.54** | 0.06 / 0.54 | 33 / 12 |
| stone corridor | 1,488, 82,127 | 60 / 60 | 9.7 / 11.9 | 8.99 / 10.41 | **-1.42** | 0.15 / 1.31 | 35 / 5 |
| Waterfall Cavern, dark first tunnels | 2,043, 116,682 | 59 / 36 | 14.3 / 16.4 | 13.80 / 15.70 | **-1.90** | 0.20 / 1.85 | 14 / 10 |
| Waterfall Cavern, waterfall view | 1,737, 106,043 | 60 / 42 | 13.3 / 15.3 | 11.46 / 13.24 | **-1.78** | 0.18 / 1.68 | 22 / 67 |
| the beach, sea view | 1,902, 127,743 | 44 / 40 | 15.4 / 16.1 | 12.35 / 14.21 | **-1.86** | 0.21 / 2.02 | 11 / 26 |
| the beach, cliffs and sand | 1,445, 114,557 | 60 / 59 | 12.0 / 13.6 | 10.42 / 12.00 | **-1.58** | 0.19 / 1.83 | 42 / 61 |

The save room's busy difference is mostly its StoreImage wait (0.9 / 3.9 ms), not the change. The unpack columns
include the counter's two clock reads per UNPACK (1,360-4,243 UNPACKs per frame), the same in A and B.

**What is left below 60 in run A:** the beach sea view (42-45 FPS) and one Waterfall Cavern view (A 189-205 s, 40 FPS)
have the GS thread at 17-20 ms of CPU per frame, with the game thread waiting 0.9-2.7 ms for it in the readback's
drain; own work there is under 14 ms. That is ER-316's side. The heavy tunnel moments (A 129-138 s, 32-48 FPS) have
both threads near or over the line (game busy 15-17, GS thread 13-17).

### 53.4 GPU safety

The watchdog (`work_er364\scripts\watchdog.ps1`) was proven on a planted line before each run; 0 driver events, no
`DEVICE_LOST`, one GPU job at a time. **A hole found and closed:** the app starts background PowerShell with an encoded
command, so a watchdog that finds a run script by its command line (this card's first version; ER-358's kill list is
the same kind, Unconfirmed there) never sees it, and neither does a "is the watchdog alive" check. Now the run script
writes its PID for the watchdog to kill and refuses to launch Hardware without a heartbeat under 20 s old; both proven.

### 53.5 Files

- Recomp: `patches/er364_vif1_unpack.patch` (patch 41, after 40, SHA-1 b741e7e6; `patch -p1 --binary`; before tree +
  patch = `game_build` byte for byte), its row in `patches/README.md`, this section.
- `game_build`: patches 1-41, counters removed (five sources at their earlier MD5s, no counter string in the exe).
- Outside git, `C:\rs\recomp\work_er364`: `scripts\`, `pre\`, `pre_diag\`, `a\`, `b\`, `applytest\`, `bin\`, `logs\`,
  `shots\`, `ab_sheet.png`, `ab_table.txt`, `matrix_sw.txt`, `watchdog*.txt`.

### 53.6 Not verified / Unconfirmed / Unofficial

- **Not verified**: the final exe was not run live (its sources are the A / B build's less the counters); Software live;
  the beach in check mode (run C2 ended in the cave); the exact count of live comparisons (read from the counters).
- **Unconfirmed**: one run each for A and B; the GS thread as the cause of the two remaining views (from the counters,
  no profile); this port's UNPACK behaviour against a real PS2 was not examined (the card keeps it as it was).
- **Unofficial**: the spot labels other than "Waterfall Cavern"; "own work".

## 54. ER-316: the Hardware renderer's host work on the GS thread, the same commands to the GPU (ER-280 follow-up 3) (Sun 6 - Mon 7 Dec 2026)

Written by ER-316 (Opus 5.5, high, Ultracode off), Sun 6 Dec 2026, 20:14-21:40, and Mon 7 Dec, 00:35-01:05 and 08:39-09:00
Eastern (Windows was shut down in between);
LuciDin drove the live runs (A 21:25, B 21:30, C 21:35, D2 00:38). Question (handoff ER-316): at the beach sea view and
one cave view the GS thread took 17-20 ms per frame; where does it go, and can it be cut with the same output?

**Short answer: the GS thread no longer binds anywhere measured.** Without timers (ER-364's run A against run C
here), at the beach sea view it falls from about 18 to about 6 ms per frame and the view goes from 44 to **60 FPS**; in
the cave view (the cave with the flying insects) from about 17.5 to about 6 ms, 40 to **53-60 FPS**, and the game
thread is the limit there now (14.1-14.4 ms of CPU per frame). The largest cost was one loop: `markGpu` tested all 512 memory pages for every primitive, about
23,000 times a frame. The GPU receives byte-identical commands and data. Patch 42 (`er316_gs_host.patch`), switch
`PS2X_GS_HW_HOST` (unset or `new` = new, default; `old` = the original code; `check` = proof mode).

### 54.1 Where the time went (ms per game frame; Hardware HF; live, medians)

`PS2X_GS_HW_HOSTTIME=1` now splits a draw into its parts, and `PS2X_GS_HW_HOSTTIME_EVERY=<s>` prints a line during the
run (closing the window skips the exit line). B = original, A = new, one build, card 2 = `p.ps2`, save 2. The timers
themselves cost about 1-2 ms per frame in both.

| Part | Beach sea, original | Beach sea, new | Insect cave, original | Insect cave, new |
|---|---|---|---|---|
| primitives per frame | 23,188 | 22,630 | 20,642 | 21,061 |
| page states, pass tests, admission (`markGpu`) | **9.56** | 1.61 | **8.30** | 1.49 |
| triangle set-up (soft float) | **4.89** | 0.46 | **4.32** | 0.45 |
| pass data built and staged | 1.71 | 1.25 | 1.71 | 0.93 |
| page sets | 1.23 | 0.65 | 0.84 | 0.60 |
| call, lock, rest of a draw | 1.23 | 1.26 | 1.09 | 1.20 |
| record from the batch | 0.72 | 0.80 | 0.63 | 0.76 |
| tile lists and block counters | 0.62 | 0.60 | 0.54 | 0.55 |
| dispatches and GPU submits | 0.60 | 0.78 | 0.38 | 0.46 |
| CLUT loads, transfers, other | 0.54 | 0.65 | 0.60 | 0.70 |
| **host time, all parts** (waits for the GPU 0.1-0.2) | **21.2** | **8.1** | **18.4** | **7.1** |
| GS thread CPU per frame | 21.7 | 10.3 | 19.2 | 10.1 |
| FPS | 40 | 58 | 40 | 46 |

The save room, the control, needs about 1 ms (1,190 primitives; A) and holds 60 in both. Spike 50 read the largest part
as tile binning from a sampler: `markGpu` was inlined into `submitTile`, so its loop counted as binning. A line-level
profile (`work_er316\scripts\leafprof.cpp`) of a CPU-only replay corrected that: binning itself is 0.6 ms.

### 54.2 The changes (patch 42)

| Change | Why the result is the same |
|---|---|
| `markGpu` / `markHost` visit only the pages set | the same pages get the same state |
| the triangle set-up uses the CPU's own SSE arithmetic (`er316_host.h`) | the soft float reproduces exactly that arithmetic (ER-276); used only when the thread's rounding mode, FTZ and DAZ are the primitive's and no NaN appears, else the soft float runs |
| the pass data is written once, straight into the staging ring | the same bytes (the original zeroed a vector, filled it, then copied it) |
| page sets remembered from the last primitive, set tests and block counters in SSE | the same sets, tests and counters |
| the GS thread reads a primitive where it lies in the ring | the same bytes, one copy less |
| the GS thread is woken after 256 KiB of queued work instead of 16 (Hardware only; `PS2X_GS_THREAD_WAKE=<KiB>`) | only when it runs changes |

The last one is a consequence of the others: the faster GS thread empties the ring and sleeps about 150 times a frame,
and the game thread pays for each wake. Run C switched the setting every 4 s while LuciDin stood still:

| Spot | Wake at | FPS | Game thread CPU | GS thread CPU | Sleeps in 4 s |
|---|---|---|---|---|---|
| beach sea | 16 KiB | 60 | 13.1-13.2 | 8.4-8.5 | 34,000-36,000 |
| beach sea | 64 KiB | 60 | 13.1 | 7.7-7.8 | 12,000 |
| beach sea | **256 KiB (chosen)** | 60 | **12.7-12.8** | **6.1-6.3** | 4,100-4,600 |
| insect cave | 16 KiB | 48-54 | 14.5-14.7 | 7.7-8.8 | 21,000-23,000 |
| insect cave | 64 KiB | 55-58 | 14.4 | 6.6-7.2 | 10,000 |
| insect cave | **256 KiB (chosen)** | 53-60 | **14.1-14.4** | **5.3-5.9** | 3,200-3,800 |

Waits for the GS thread rise by about 0.05 ms per frame at 256 KiB. Software keeps 16 KiB.

### 54.3 Proofs

| Proof | Result |
|---|---|
| CPU only: the whole GPU command stream (every dispatch and its constants, copy, fill, submission, and a hash of every byte staged; new diagnostic `PS2X_GS_HW_DRYHASH=1`), original against new | **43 of 43 captures identical** |
| CPU only: `er316_setup_test` (new tool): the new set-up against the kernel's in all 16 MXCSR modes | 640 M triangles (612 M through the new code), 40 M counter rows, **0 differences**; planted errors caught |
| Check mode (`PS2X_GS_HW_HOST=check`) with five planted errors | each reported at once |
| Full replay matrix (43 captures, Software against Hardware) | 1,419 replays, **860 of 860 Hardware replays equal to Software** (559 default, 301 with other switches), 344 check-mode replays with 0 mismatches |
| Fuzz, 6 runs (one in soft float, three in check mode) | 16,000 steps, 0 differences |
| Live check D2 (`PS2X_GS_THREAD=check` + `PS2X_GS_HW_HOST=check`, 260 s: save room, caves, waterfall, the beach) | **13,460 frames, 19,200 memory and state compares, 5,740 read values: 0 mismatches** |

The matrix, the live check and the second stream comparison ran on the final code; the fuzz and the short matrix (86 of
86 equal) ran before the wake change, which touches neither tool's draws.

### 54.4 What binds now

- **The insect cave: the game thread**, 14.1-14.4 ms of CPU per frame (ER-377 and ER-254 are its cards).
- **A marble hall with statues** (from another save of LuciDin's, run A 235-263 s): 30-53 FPS, game thread 15-17 ms,
  GS thread 3-10. Not surveyed before.
- **Cave tunnels, run A 73-92 s**: 30 FPS, game thread 22-27 ms: most likely ER-273's heavy doorway spot (Unconfirmed).

### 54.5 GPU safety

One GPU job at a time; heartbeat, PID and STOP files (`work_er316\scripts\watchdog.ps1`, `gpu.sh`). 0 driver events, no
real `DEVICE_LOST`. The watchdog was proven on a planted line before the first GPU job, before runs D and D2 and before
both parts of the full matrix. **Runs A, B and C relied on the first proof** (same instance, heartbeat checked at each launch): the
rule asks for a proof before every run, so that was a slip.

### 54.6 Files

- Recomp: `patches/er316_gs_host.patch` (patch 42, after 41, SHA-1 4617bd40; `patch -p1 --binary`; before tree + patch =
  `game_build` byte for byte), its row in `patches/README.md`, the switches in `README.md`, this section.
- `game_build`: patches 1-42, no temporary code.
- Captures: `E:\Claude\Project Ringsmith\captures\gs\er316\` (`gs_20261206_212659_0` the insect cave, `_212744_1` the beach sea).
- Outside git, `C:\rs\recomp\work_er316`: `scripts\`, `pre\`, `a\`, `b\`, `applytest\`, `bin\`, `logs\`, `shots\`,
  `A_sheet.png`, `D_sheet.png`, `matrix_all.txt`, `capped.txt`, `fuzz1.txt`, `watchdog*.txt`.

### 54.7 Not verified / Unconfirmed / Unofficial

- **Not verified**: the final build's speed without check mode (run C is the same code plus the temporary switching);
  Software live; another GPU or CPU; the game after a device loss keeps the 256 KiB setting.
- **Unconfirmed**: one run each for A, B and C, views matched by screenshot and primitive count; about 1-2 ms for the
  timers' own cost.
- **Seen, not looked into**: white dots along the wall edges of the insect cave (run A, 100 s; ER-364's run A, 200 s).
- **Unofficial**: the switch names; "insect cave", "marble hall" and the other spot labels except "Waterfall Cavern".

## 55. ER-377: bulk XGKICK cycles and a bulk run end (ER-365's build card 1) (Mon 7 - Tue 8 Dec 2026)

Written by ER-377 (Opus 5.5, medium, Ultracode off), Mon 7 Dec 2026, 09:06-09:54 and 14:53-15:00, and Tue 8 Dec,
02:15-02:46 Eastern; LuciDin drove the live runs (check 02:38, A / B 02:41). Question (design `vu1_recomp_design.md`
11.3 step 1): stop the translated VU1 programs calling the runtime once per VU cycle, with every result the same.

**Short answer: the VU1 runs take 0.45-0.66 ms per frame less at two dip spots (estimate -0.3 to -0.8: confirmed).**
The insect cave goes from 52 to 57 FPS (median); it is still not a steady 60. Live check mode: 1.18 million runs
compared, 0 mismatches. Patch 43 (`er377_vu1_bulk.patch`), switch `PS2X_VU1_BULK` (unset or `1` = bulk, default, on
LuciDin's yes of Sun 6 Dec; `0` = the original calls).

### 55.1 The change (patch 43; `ps2_vu1_recomp.cpp` only, no generated or EE file rebuilds)

- **`Ctx::xgkickCycles(n)`** called `progressXgkick` n times. A transfer moves one qword every second cycle, so the
  new code works out the number of qwords and moves them at once. Inside one GIF tag's data nothing happens but the
  copy, so that part is a single copy (a step past the design's one loop per qword).
- **`Ctx::flush()`** (the run's end) stepped cycle by cycle, scanning about 50 queue slots each time. When only the
  XGKICK is pending (always so at these programs' ends) it now moves the rest of the packet and sets the exact end cycle
  and ER-104's hint. With anything else pending it runs the original.
- The loop is a second copy of `progressXgkick`'s body; a comment says to keep them in step.

### 55.2 Proofs

| Proof | Result |
|---|---|
| 13 VU1 captures, `PS2X_VU1_BULK` 0 / 1 x `PS2X_VU1_FAST` 0 / 1, `PS2X_VU1_RECOMP` 1 and check | 0 differences; 129,559 runs compared per check pass, **0 mismatches**, 0 bookkeeping-only; every run translated and ended |
| The same with `PS2X_XGKICK_PATH=check` and `PS2X_SPEEDUPS=check` | 0 violations |
| The same in check mode with `PS2X_XGKICK_PATH=0`, then `PS2X_SPEEDUPS=0` | 0 mismatches each |
| Forced bail-outs (`--debug-bail`), 2 seeds, mode 1 and check | about 67,000 bail-outs per pass, 0 differences, 0 mismatches |
| `--budget` stops, 15 budgets, then 6 more on the final build | 0 mismatches; 21,317 runs of the 6 stopped inside a transfer |
| Damaged captures (new `--mutate SEED`), 3 seeds, check mode | about 54,000 runs per seed stopped on a packet error, 0 mismatches |
| New `er139_vu1_replay --xgkick-fuzz N`: random transfers, damaged tags, stores in between; original against bulk after every step, error lines included | 855,000 transfers, 5.4 M compares, **0 differences** |
| Four planted errors | the fuzz caught all 4, check mode 3 (the fourth, the hint, is overwritten by the generated code) |
| Live check (`PS2X_VU1_RECOMP=check`, Hardware HF, about 115 s) | **1,179,648 runs compared at the last line, 0 mismatches**, 0 bookkeeping-only |

The GS replay matrix was not run: it runs none of this code.

### 55.3 Offline timing

Replays pinned to one core, both paths alternating (7 rounds of 9 passes, 9 captures): **5-12% faster, 0.2-1.1 ms per
frame**. The machine was not idle; by best pass the gain is 7-10%.

### 55.4 Live A / B (ms per game frame; Hardware HF; temporary counters, in a separate exe)

One run; the game switched path by itself every 4 s while LuciDin stood still, so both see the same view. "Paired" sets
each 4 s stretch against the mean of the stretches before and after it (standard error in brackets), which cancels drift.

| Spot | VU1 runs per frame | FPS new / old | VU1 new / old | VU1, paired | Own work new / old | Own work, paired | Seconds new / old |
|---|---|---|---|---|---|---|---|
| dark first tunnels | 2,043 | 49 / 48 | 8.71 / 9.28 | **-0.45** (0.07) | 14.29 / 14.71 | -0.31 (0.10) | 15 / 17 |
| insect cave | 2,433 | 57 / 52 | 9.26 / 9.85 | **-0.66** (0.07) | 13.92 / 14.40 | -0.69 (0.14) | 48 / 47 |

The tunnels ran at about 48 FPS on both paths, below ER-364's 59: other sessions may have been building (DISP-11 said so;
the load was not logged during the run), so read the differences here, not the levels.

### 55.5 The per-run fixed cost: measured, no trim built

A run of an empty translated program costs 88 ns from `MSCNT` (nearly all runs) and 180 ns from `MSCAL`: about 0.17 ms
per frame at 1,900 runs, 0.22 at 2,433. Most of it is the entry-state scan (`canonical()`), 65 ns: 0.12 ms at 1,900
runs, 0.16 at 2,433, if it cost nothing at all. A faster scan would save part of that, so it stays under the card's
0.15 ms bar (a judgement: no faster scan was built).

### 55.6 GPU safety

The watchdog was proven on a planted line before each launch (`work_er377\scripts\golive.ps1` does both in one step); one GPU
job at a time, 0 driver events, no real `DEVICE_LOST`. A first launch (Mon 14:57) was closed within seconds when LuciDin
put the runs off.

### 55.7 Files

- Recomp: `patches/er377_vu1_bulk.patch` (patch 43, after 42, SHA-1 97fc6da4; `patch -p1 --binary`, CRLF; before tree +
  patch = `game_build` byte for byte), its row in `patches/README.md`, the switch in `README.md`, this section.
- `game_build`: patches 1-43, no counters.
- Outside git, `C:\rs\recomp\work_er377`: `scripts\`, `pre\`, `bin\`, `gen_debug\`, `abdir\` (the counters exe), `logs\`, `shots\`.

### 55.8 Not verified / Unconfirmed / Unofficial

- **Not verified**: the final exe's speed (it ran live only in check mode); the insect cave in check mode (the run's
  route was not read back); Software live; the marble hall; the check run's last runs after the last printed line.
- **Unconfirmed**: one A / B run; background load as the reason for the tunnels' lower FPS.
- **Unofficial**: the switch and function names; the spot labels other than "Waterfall Cavern".

## 56. ER-400: the function map after the decomp's SDK names (Tue 8 Dec 2026)

Written by ER-400 (Opus 5.5, medium, Ultracode off), Tue 8 Dec 2026, 02:46-02:50 Eastern. Question: since ER-394 the decomp's
symbol ELF has real names (`memcpy`, `sinf`, `printf` ...); would the next regeneration bind them to the runtime's own
versions? Nothing was regenerated, rebuilt or run.

**Short answer: no, names do not reach it.** But a function the decomp split off at 02:48 (0x001D8220) would have changed
the map and switched on a dormant binding; section 57 (ER-404) keeps the game's map.

### 56.1 The comparison

First made from the 02:31 build: a copy of `Decomp\build\SLUS_200.15.syms.elf` (SHA-1 bb9197bd) into `C:\rs\recomp\work_er400`.

| Compared with the game's own inputs | Result |
|---|---|
| Function map (`split_functions.csv`) | **byte-identical** (SHA-1 c53d8c32): 3,609 functions, the same names, starts and ends |
| `cfg_split.toml` against ER-036's, the last regeneration | the same except its two path lines; the same 240 stub bindings, all by address (239 take effect, 56.4) |
| `game_build`'s generated files against ER-036's output | identical, so that is the game's own input |

### 56.2 Why the names do not reach the recompiler

- `syms_to_csv.py` writes `func_<address>` for every row, whatever the symbol is called (ER-074).
- The `func_...` aliases beside the new names have no size, and the script takes only symbols with one. A sized one would
  stop it with an `overlap` error, not change the map quietly.
- The recompiler's other input is the shipped ELF, which has no symbols at all, so neither its symbol table nor its
  relocations can bring a name in.

### 56.3 What it would do with names

The recompiler does bind by name: `isStubFunction` takes any function whose name is in its runtime list (allowing one
leading underscore more or less). Of the 138 named functions, 24 are already bound, by address. If names reached it, **four
more would be replaced**: `srand`, `vfprintf`, `__malloc_lock`, `__malloc_unlock`. So the address names must stay.

### 56.4 The new split at 0x001D8220 (Decomp 8dfd5f2)

| | Before | After |
|---|---|---|
| Map | `func_001D8148` to 0x001D82F4; 3,609 functions | `func_001D8148` to 0x001D821C, then `func_001D8220` to 0x001D82F4; 3,610 |
| `sceCdInitEeCB@0x001D8220` (an analyzer binding) | no effect: not a function start, so the shipped code is recompiled | **would replace the function with the runtime's version** |

- Nothing found calls 0x001D8220: no jump, branch, data word or `lui` pair in the shipped ELF reaches it. The game's
  generated `func_001D8148` already has an entry there, so the shipped code would run if something did.
- So the recompiled code does not need the split, and section 57 joins the two rows again. Whether the runtime's
  `sceCdInitEeCB` is as good as the shipped code was not looked at.

### 56.5 A weak point (fixed by section 57)

`syms_to_csv.py` took the three functions the split labels as data (0x001D73D0, 0x001D7658, 0x001DECA0) only while they were
called `func_...`. If the decomp named one, its row would drop out without an error, and calls to it would end at a missing
target, as before ER-074.

### 56.6 Not verified

- Regenerating itself (not part of this card). The ELFs were the 02:31 and 02:48 builds; later merges need the check again.
- A call to 0x001D8220 through an address computed some other way.

## 57. ER-404: the function map cannot change unnoticed (ER-400 follow-up) (Tue 8 Dec 2026)

Written by ER-404 (Opus 5.5, medium, Ultracode off), Tue 8 Dec 2026, 02:51-02:51 Eastern. Only `tools/recomp/syms_to_csv.py`
changed; nothing was regenerated, rebuilt or run.

- The three data-labelled functions are taken **by address**, whatever they are called; if one is missing the script stops.
- `func_001D8220` is **joined** to `func_001D8148` again (56.4), as in the game's map.
- If the map differs from the game's in **any** way (its row count, or the SHA-1 of the whole CSV), the script says so, writes
  nothing and exits 1. `--accept-changes` writes it anyway, for a change that has been looked at; a missing one of the three
  still stops it.

| Input | Result |
|---|---|
| main's ELF (Decomp fdc5603, with the split) and the 02:31 ELF (without) | 3,609 functions, SHA-1 **c53d8c32**, the game's map |
| Each of the three renamed | the same map (a rename is no longer an error) |
| Each of the three removed | stops, nothing written; for 0x001D73D0 also with `--accept-changes` |
| Another function removed, or shortened with the count unchanged | stops, nothing written |

**ER-408 (Tue 8 Dec 2026):** the decomp has func_001D73D0 in C since ER-407, so its symbol stops before the pad word and the map came
out different (505d1801). The script's `ENDS` table keeps that row's old end, 0x001D7408: the map is c53d8c32 again, from the ELF
before and after. An end that is not the symbol's own or one word past it, or that reaches into the next row, stops the script.

## 58. ER-378: the tight VU1 path, part 1 (ER-365's build card 2) (Tue 8 Dec 2026)

Written by ER-378 (Opus 5.5, high, Ultracode off), Tue 8 Dec 2026, 03:09-03:36 and 10:07-11:20 Eastern; LuciDin drove the
live runs (check 11:00, A / B 11:07). Question (design `vu1_recomp_design.md` 11.3 step 2): make the translated VU1
programs faster as a third generated function, with every result the same.

**Short answer: the VU1 work drops by 2.8-3.9 ms per frame (about a third), and all three spots measured reach 60 FPS.**
The card as written (helpers inlined, double constants as bit patterns) gives 0.6-1.0 ms of that; the rest comes from two
changes found on the way and added on LuciDin's yes ("Yes, add them", Tue 8 Dec, about 03:33). Patch 44
(`er378_vu1_tight.patch`), switch `PS2X_VU1_TIGHT` (unset or `1` = the tight path, the default on LuciDin's yes of Sun 6
Dec, design Q12; `0` = the paths before it). Live check: 4.0 million runs compared, 0 mismatches.

### 58.1 The change

The generator writes `runTight` beside `runT<false>` and `runT<true>`, which stay as they were. It is `runT<true>`'s text
with four differences:

| Change | Part | Why the result is the same |
|---|---|---|
| every helper inlined: `[[msvc::flatten]]` on the function | card | the same code, no calls |
| double constants as bit patterns (copies of `fmac` and `ftoi` in `ps2_vu1_tight.h`) | card | the same values; the conversions raised no exception bit |
| a register is copied 16 bytes at a time (VF and ACC commits, LQ, SQ), not lane by lane | added | the same lanes written; before, the next 16-byte read had to wait for four 4-byte writes (the likely reason, not measured apart) |
| MAC, status and sticky bits built in one vector | added | the same compares, then integer instructions only |

- **The attribute:** MSVC 14.41 accepts and honours both forms. `[[msvc::forceinline_calls]]` is not recursive and left 481
  calls in program 0x1000; `flatten` left none of the helpers.
- Two small copies more, so that no library call is left: DIV's sign test, and ELENG's square root as one instruction.
- `PS2X_VU1_FAST=0` still means the original path, whatever `PS2X_VU1_TIGHT` says.

### 58.2 The compiled code

`runTight` calls only the runtime (`xgkickCycles`, `setCycle`, the bail-out calls and so on) and the compiler's stack check.
`runT<false>` and `runT<true>` compile to the same 142,040 instructions as before, in both programs.

| Program 0x1000 | `runT<true>` | `runTight` |
|---|---|---|
| whole function, instructions / calls | 39,962 / 687 | 32,632 / 110 |
| vertex loop, instructions per pass | 3,831-3,950 | 3,122-3,250 |
| vertex loop, stack references per pass | 440-642 | 354-407 |

### 58.3 Proofs

| Proof | Result |
|---|---|
| 13 VU1 captures: `PS2X_VU1_TIGHT` 1, unset and 0; `PS2X_VU1_FAST` 0 / 1; `PS2X_VU1_RECOMP` 1 and check | 0 differences; 129,559 runs compared per check pass, **0 mismatches**, 0 bookkeeping-only; every run translated and ended |
| Forced bail-outs (`--debug-bail`), 5 seeds, mode 1 and check; 120 more seeds on one capture, mode 1 | 1.47 million bail-outs, **all 607 pair boundaries hit**, 0 differences, 0 mismatches |
| `--budget` stops, 18 budgets, check mode | 0 mismatches, 0 bookkeeping-only |
| Damaged captures (`--mutate`), 3 seeds, check mode | about 54,000 runs per seed stopped on a packet error, 0 mismatches |
| `--xgkick-fuzz`, 3 seeds | 300,000 transfers, 1.9 million compares, 0 differences |
| Helper tests, random (4 MXCSR modes) and exhaustive, exception bits included | 0 differences: FTOI over all 2^32 values; ADD, SUB, MUL, MADD, MSUB, DIV and ELENG over 2^32 cases each; the square root over every value it can get |
| 13 planted errors | all caught: 7 in the helpers (by the tests, 3 of them by the replays too), 6 in the generated text (by check mode) |
| Live check (`PS2X_VU1_RECOMP=check`, Hardware HF, 390 s: the tunnels and the insect cave) | **3,997,696 runs compared at the last line, 0 mismatches**, 0 bookkeeping-only |

`er139_vu1_tests` passes 57 of 58. The one failure is the known one ("MSCAL can start a VU1 XGKICK program and update GS
VRAM", section 30.2); with `PS2X_GS_THREAD=0` all 58 pass, which supports ER-258's guess that the GS thread causes it.
The GS replay matrix was not run: it runs none of this code.

### 58.4 Offline timing (replay, ms per frame, medians of 5 rounds of 9 passes; one pinned core, quiet machine)

| Capture | Before (`TIGHT=0`) | The card as written | Tight path | Change |
|---|---|---|---|---|
| vu1_20261126_163429_1 | 2.11 | 2.02 | **1.40** | -34% |
| vu1_20261126_163454_2 | 5.06 | 4.87 | **3.32** | -35% |
| vu1_20261126_163524_3 | 5.07 | 4.88 | **3.32** | -35% |
| vu1_20261126_164622_1 | 8.44 | 8.15 | **5.43** | -36% |
| vu1_20261128_041758_1 | 2.50 | 2.40 | **1.62** | -35% |
| vu1_20261128_041813_2 | 5.65 | 5.43 | **3.67** | -35% |
| vu1_20261128_041821_3 | 5.66 | 5.44 | **3.69** | -35% |
| vu1_20261128_042144_1 | 7.59 | 7.33 | **4.88** | -36% |
| vu1_20261128_042203_2 | 7.58 | 7.33 | **4.88** | -36% |
| vu1_20261128_042246_3 | 7.60 | 7.33 | **4.88** | -36% |
| vu1_20261128_142733_1 | 7.81 | 7.44 | **4.98** | -36% |
| vu1_20261128_142743_2 | 7.70 | 7.44 | **4.95** | -36% |
| vu1_20261128_142805_3 | 6.93 | 6.72 | **4.40** | -36% |

That is 1.51-1.57x; the card as written alone is 1.03-1.05x, under its estimate of 1.1-1.25x.

### 58.5 Live A / B (ms per game frame; Hardware HF; temporary counters, in a separate exe)

One run; the game switched by itself every 4 s (before, tight, before, as written) while LuciDin stood still. "Paired" sets
each 4 s stretch against the mean of the "before" stretches around it (standard error, number of stretches).

| Spot | VU1 runs per frame | FPS before / tight | VU1 before / as written / tight | VU1, tight, paired | Own work before / tight | Own work, tight, paired |
|---|---|---|---|---|---|---|
| dark first tunnels | 2,043 | 58 / 60 | 8.96 / 8.30 / 6.08 | **-2.79** (0.08, 2) | 13.8 / 10.8 | -2.77 (0.27, 2) |
| insect cave | 2,433 | 59 / 60 | 9.70 / 9.26 / 6.77 | **-2.99** (0.13, 6) | 13.7 / 10.6 | -3.04 (0.22, 6) |
| marble hall | 3,843 | 56 / 60 | 11.45 / 10.31 / 7.58 | **-3.87** (0.04, 12) | 15.4 / 11.3 | -4.03 (0.07, 12) |

- The card as written alone, paired: -0.64 (0.06, 2), -0.59 (0.26, 6), -1.04 (0.14, 12).
- **Load, logged this time:** other programs used 18% of the machine (median) in the tunnels, 28% in the insect cave, 11% in
  the marble hall. The insect cave's first minute was the busiest (40-50 FPS on every path), so its levels above are
  from the later, quieter part; its paired figures use all of it.

### 58.6 What is left of ER-379 (Unconfirmed)

The added copies already remove the waiting that ER-379's "state in locals" was to remove. Left: the register copies through
memory themselves, about 100 bookkeeping stores per loop pass, and MAC words that nothing reads. A guess from the instruction
counts: 1.1-1.3x on the VU1 part, **-0.6 to -1.7 ms per frame**. The three spots here hold 60 FPS without it.

### 58.7 GPU safety

The watchdog was proven on a planted line before each of the two launches; one GPU job at a time, 0 driver events, no real
`DEVICE_LOST`.

### 58.8 Files

- Recomp: `tools/recomp/vu1recomp/gen.py`, `__main__.py`; `patches/er378_vu1_tight.patch` (patch 44, after 43, SHA-1
  07b98ae3; `patch -p1 --binary`, CRLF; before tree + patch = `game_build` byte for byte), its row in `patches/README.md`,
  the switch in `README.md`, `tools/recomp/ER-139_vu1_recomp.md`, this section.
- `game_build`: patches 1-44, no counters. One patch for both parts: the card as written was never shipped alone.
- Outside git, `C:\rs\recomp\work_er378`: `scripts\`, `pre\`, `bin\`, `v1\` (the card as written), `gen_debug\`, `plant\`,
  `abdir\` (the A / B exe), `logs\`, `shots\`.

### 58.9 Not verified / Unconfirmed / Unofficial

- **Not verified**: the final exe's speed outside check mode (the A / B exe has the same path plus counters); the marble
  hall in check mode; Software live; other places; another CPU.
- **Unconfirmed**: one A / B run, with two paired stretches in the tunnels; why the 16-byte copies help; 58.6's estimate.
- **Unofficial**: the switch and function names; the spot labels.

## 59. ER-359: where the port still dips below 60 FPS after patch 44 (ER-378 follow-up) (Tue 8 Dec 2026)

Written by ER-359 (Opus 5.5, medium, Ultracode off), Tue 8 Dec 2026, 11:25 to 23:30 Eastern; LuciDin drove five live
runs (11:28, 11:32, 15:00, 15:05, 23:13). Question (handoff ER-359): with the final build (`game_build`, patches 1-44,
Hardware HF, no counters), which places still fall below 60 FPS, what binds each, and which card would fix it. Nothing
was built and nothing in `game_build` changed.

**Short answer: one place dips hard, and one cutscene dips a little.** Every spot that dipped before (spikes 49-51, 54,
58) now holds 60: the dark first tunnels, the pool, the waterfall close up, the insect cave, the brick doorway on the
way back, the beach sea and cliffs, and a stone hall that is most likely ER-316's marble hall (Unconfirmed). A free-play run over eleven minutes and more areas found
**Worshipping Area** (the game's own name, pause menu) at a steady **30 FPS**: the game thread takes 16.8-18.2 ms per
frame, so every frame misses a VBlank. The **NEWGAME opening's first 12 s** run at 49-56 FPS with no single thread over
16.7 ms (game thread 12.1, GS thread 7.9, GPU about 70% busy). The rest are one-second drops at area loads and a few
views at 56-59. So sound should not start yet if every scene must hold 60: Worshipping Area needs about -3 to -4.5 ms
on the game thread.

### 59.1 Runs (card 2 = `p.ps2`; console hidden, muted, window on the secondary monitor, pad on)

Final build `game_build\out\game\ps2xRuntime\ps2EntryRunner.exe` (built 10:33, patch 44 as shipped; no `ER272D` or
`er378ab` string). Scripts in `C:\rs\recomp\work_er359\scripts` (copies of ER-378's with: the FPS log, a load log once a
second, `load.ps1`: machine CPU, the game's CPU, everything else, GPU load and clock from `nvidia-smi`, the game's
memory; screenshots named by real elapsed seconds, and in the free-play script also at the first second of every dip
below 58; `run_auto.ps1` starts ER-104's sampler by itself for 40 s after 20 seconds under 45 FPS). The watchdog was
proven on a planted `VK_ERROR_DEVICE_LOST` line before each of the five launches; one GPU job at a time; no driver event
and no `DEVICE_LOST` during the card (Windows Error Reporting re-sent its old queue of GPU timeout reports at 11:47, all
with dump files from 4 Dec and earlier; the last `nvlddmkm` event is 4 Dec 10:36).

| Run | Start | Kind | Route | Result |
|---|---|---|---|---|
| R1 | 11:28 | fixed spots, 5 s shots | save 2: save room, corridor, Waterfall Cavern (dark first tunnels, pool, waterfall close up, insect cave, way back), the beach (sea, cliffs, a walk), pause menu | 193 s, 60 FPS at every spot |
| P1 | 11:32 | free play (LuciDin's stress test, DISP-12's plan), 10 s shots and dip shots | save 3: Waterfall Cavern with enemies and magic, a valley, a village, the marble hall, a hut, the Magic Ring menu (several minutes), the stone-dais room, then Worshipping Area | 695 s; the one long dip at the end |
| S1 | 15:00 | free play with the sampler on all the time (FPS not valid) | save 7 (Disposal Valley), a night view at 30, a save to card 1 and card 2 | 221 s |
| H1 | 15:05 | measured, sampler started by itself | LuciDin's new save (card 1) near Worshipping Area, the area itself, pause menu, then the title, NEWGAME and the whole opening up to the first cave | 528 s; sampler at 70-110 s and 111-151 s |
| C1 | 23:13 | NEWGAME opening with the sampler and the GPU command profile (`PS2X_GS_HW_CMDPROF_EVERY=2`; FPS not valid) | the opening | 117 s |

### 59.2 The table (per second medians; ms per frame = the thread's CPU ms per second over the FPS)

| Place (labels Unofficial unless the game's) | Run, seconds | FPS median / lowest | Game thread ms | GS thread ms | GPU busy | Other load | Binds |
|---|---|---|---|---|---|---|---|
| save room, corridor | R1 19-29 | 60 / 60 | 4.4 | 1.7 | 32% | 5% | - |
| Waterfall Cavern, dark first tunnels | R1 33-43 | 60 / 60 | 11.3 | 4.7 | 41% | 29% | - |
| the pool | R1 57-61 | 60 / 59 | 13.5 | 6.4 | 60% | 28% | near the line |
| the waterfall, close up | R1 64-73 | 60 / 60 | 10.1 | 3.4 | 42% | 28% | - |
| the insect cave | R1 95-103 | 60 / 60 | 11.2 | 5.9 | 46% | 32% | - |
| the way back (tunnels) | R1 104-134 | 60 / 60 | 10.2 (max 12.4) | 2.9 | 37% | 27% | - |
| the brick doorway on the way back (ER-371's spot; LuciDin walking, enemies alive) | P1 51-56 | 60 / 60 | 11.0 | 3.4 | 35% | 29% | - |
| the cave with the beasts, combat and magic | P1 60-156 | 60 / 59 | 9.7 (max 13.1) | 3.2 | 36% | 27% | - |
| the beach, sea view | R1 137-145 | 60 / 60 | 9.3 | 6.4 | 47% | 24% | - |
| the beach, cliffs; a walk along it | R1 146-190 | 60 / 60 | 7.2-7.9 | 1.2-3.8 | 26-36% | 24-30% | - |
| a village, first view | P1 159-164 | 58 / 58 | 14.2 | 9.2 | 68% | 28% | game thread, just over 14 |
| the village | P1 164-179 | 60 / 59 | 12.4 | 3.0 | 35% | 29% | - |
| a stone hall (most likely ER-316's marble hall) | P1 182-222 | 60 / 59 | 4.0 | 2.0 | 34% | 27% | - |
| a valley, on the way back | P1 232-264 | 60 / 56 | 13.0 (max 14.6) | 4.3 | 44% | 12% | game thread, one view |
| Magic Ring menu (several minutes) | P1 300-626 | 60 / 58 | 11.3 | 3.1 | 47% | 4% | - |
| Disposal Valley (the game's name) | H1 20-40 | 60 / 55 | 4.2 | 1.9 | 32% | 29% | - |
| **Worshipping Area** (the game's name), walking | H1 52-66 | **30 / 30** | **18.1** | 10.9 | 52% | 5% | **game thread** |
| **Worshipping Area**, standing | H1 67-116; P1 646-671, 686-695 | **30 / 28** | **16.8-18.2** | 10.5-11.1 | 50-54% | 2-10% | **game thread** |
| Worshipping Area, another view | P1 672-685 | 60 / 42 | 12.5 | 2.0 | 36% | 2% | some views only |
| pause menu (Worshipping Area) | H1 118-146 | 60 / 60 | 1.1 | 2.0 | 46% | 7% | - |
| **NEWGAME opening, the first view (sea and cliffs)** | H1 190-201 | **52 / 49** | 12.1 | 7.9 | **70%** | 9% | **none alone** (59.3) |
| the rest of the opening (boat, beach, dialogue) | H1 202-336 | 60 / 52 | 11.8 | 5.8 | 51% | 33% | - |
| the opening, the sea at dusk | H1 323-327 | 57 / 57 | 13.9 | 9.6 | 68% | 34% | near the line |
| the first cave after the opening | H1 338-528 | 60 / 60 | 7.5-8.2 | 4.2-5.2 | 33-34% | 7-36% | - |
| area loads (each) | every run | one second at 18-37 | - | - | - | - | the load itself; not a dip target |

Background load: a decomp card compiled during R1, P1 and part of H1 (other programs 20-40% of the machine). The
Worshipping Area figures come from quiet stretches (2-10%), and P1 and H1 agree there. The quiet first cave (7.5 ms)
against the loaded one (8.2) suggests the load cost about 0.5 ms where it was present; no spot changed its FPS for it.

Stability (P1, the 11-minute free play): the game's memory stayed flat (working set 409-428 MB, private 561-575 MB from
30 s to the end); no error or warning line beyond the IOP's usual prints (`SPU:T/O`; once `yet sif hasn't been init`);
the window closed cleanly every time. **Saving works**: in S1 LuciDin saved to card 1 (`C:\rs\recomp\boot\mc0`, the port's
own card, kept between launches) and to card 2's import copy (refilled from `p.ps2` at every launch, ER-099), and in H1 the
card 1 save loaded and put him where he saved (the write path, untested since ER-099). The screenshots and the log did not
show any cost: no 60 FPS stretch lost a frame at a screenshot second (R1 every 5 s, P1 every 10 s).

### 59.3 What binds

**Worshipping Area: the game thread.** The sampler (H1, 40 s standing, 250 Hz, GameThread; its own suspensions slow the
game, so shares, not times) splits the game thread's busy time (65% of the wall at 30 FPS):

| Part | Share of busy | About ms per frame (of 18.2) |
|---|---|---|
| VU1 run, all of it | 75% | 13.7 |
| of which the generated code itself (`vu1gen_1000::runTight`) | 50% | 9.2 |
| of which XGKICK, GIF arbiter, GS frontend and the ring | 20% | 3.7 |
| of which the ring commit alone (`er141::Worker::commit`, self) | 8% | 1.5 |
| **the DMA chain buffer**: `PS2Memory::writeIORegister` builds each source-chain transfer in a fresh `std::vector` (`chainBuf.insert` per tag), so it grows, reallocates and copies (`memmove`, `memchr`, heap frees) every transfer | 11% | 2.0 |
| VIF1 unpack, EE code, IOP, scheduler, StoreImage wait | 1-2% each | under 0.4 each |

The VU1 runs do more work per frame here than anywhere measured (GS thread 10-11 ms, GPU about 50%: many primitives), the
same pattern as the old water views. S1's night view (142-165 s, 30 FPS while sampled; game thread 18-24 ms with the GS
thread at 2-11 ms) splits the same way; it is most likely Worshipping Area too (not confirmed from its pictures).
LuciDin: on the console the area is smooth (asked at 15:04), so the 30 is the port's.

**The NEWGAME opening's first view: no one thread over 16.7 ms.** Game thread 12.1 ms, GS thread 7.9 ms, GPU about 70%
busy (about 13 ms of GPU per frame), 49-56 FPS. C1's GPU profile (sampled, so per-frame times are high): HF tile raster
10-13 ms per frame, pass copies 1.6-2.1, CLUT 0.4-0.6; 2.3-2.5 M draws per 2 s window against about 1.3-2 M later in the
opening. Reading (**Unconfirmed**): the game thread waits for the GPU's copy at the StoreImage readback (spike 50: an
exact sync point), so game thread and GPU work partly in series there, and a GPU-heavy view crosses the frame. Not
measured: the readback wait itself without the sampler (the counters exe of ER-357 would show it).

### 59.4 What is left, ranked, and the cards (estimates Unconfirmed)

A spot holds 60 when the game thread stays under about 14 ms (spike 50.3; again here: the village's first view at 14.2
shows 58). Gaps: Worshipping Area 16.8-18.2 ms, so **-3 to -4.5 ms**; the opening's first view about -2 to -3 ms of
game thread plus GPU together; the near misses (village first view 14.2, a valley view 14.6, the sea at dusk 14.1,
the pool 13.5) under -1 ms.

| Rank | Lever | Worshipping Area (estimate) | Other places | Card |
|---|---|---|---|---|
| 1 | **The DMA chain buffer kept between transfers** (a member buffer cleared, not freed; the same bytes in the same order) | -1.0 to -2.0 ms (the 2.0 ms of growth and copies less the one copy that stays) | every scene that sends VU1 packets (the village, the valley, the opening) | **new**; small and exact: Opus, medium |
| 2 | **ER-370, fewer ring publications** | -0.5 to -1.2 ms (the commit is 1.5 ms here, more than ER-370's 0.1-0.3 estimate from the cave; sampler shares, so Unconfirmed) | all | ER-370 (Opus, high) |
| 3 | **ER-379, the tight VU1 path part 2** | -0.8 to -2.1 ms (1.1-1.3x on about 9.2 ms of generated code) | all VU1-heavy views | ER-379 (Opus, high) |
| 4 | **ER-254, LTCG** | -0.8 to -2.5 ms (spike 50's estimate) | all | ER-254 (Opus, medium) |
| 5 | **The opening's first view: the readback wait and the GPU** (measure the StoreImage wait there with ER-357's counters exe; then ER-348 if the GPU's raster is the half that crosses) | - | the NEWGAME opening (and any GPU-heavy view behind a readback) | new measurement card, then ER-348 |
| - | ER-371 (the enemy-dense doorway) | - | its spot holds 60 now (11.0 ms) | can be closed or folded into rank 1-3's checks |

Recommended order: **1, 2, 3**, which together (-2.3 to -5.3 ms) should bring Worshipping Area to 60 if their middles
hold; ER-254 after them as the margin (it needs LuciDin's LTCG ruling anyway); rank 5 beside them (it reads only). Then
sound can start.

### 59.5 Files

- Recomp: this section.
- Outside git, `C:\rs\recomp\work_er359`: `scripts\` (`make_live.py`, `make_play.py`, `make_auto.py`, `golive.ps1`,
  `goplay.ps1`, `gosample.ps1`, `goauto.ps1`, `gocut.ps1`, `run_er359.ps1`, `run_play.ps1`, `run_auto.ps1`, `load.ps1`,
  `load_play.ps1`, `watchdog.ps1`, `merge.py`, `sheet.py`, the docs script), `logs\live\` (R1, P1, S1, H1, C1: stderr,
  stdout, `_fps.txt`, `_load.csv`, samples), `logs\*_merge.txt`, `shots\`, `R1_sheet.png`, `P1_a.png`, `P1_b.png`,
  `S1.png`, `H1.png`, `card_backup_150407\` (a copy of `boot\mc0` / `mc1` / the import folders after S1's saves).
- `game_build`: untouched.

### 59.6 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: what binds the opening's first view (59.3); every estimate in 59.4; the sampler's shares as times (its
  suspensions slow the game thread, and it biases the GS thread towards waiting: the GS thread's samples read 96% wait
  while its CPU was 11 ms per frame); S1's night view being Worshipping Area; the about 14 ms line.
- **Not verified**: Tower of Storms and Magic Laboratory saves (not loaded; the Magic Ring room may be in the Magic
  Laboratory); a fight with many enemies at once (two at most were seen); the status sub-menus beyond the pause menu's
  first page; Software; the save to card 2's copy being read back (it is refilled at the next launch).
- **Unofficial**: the spot labels other than "Waterfall Cavern", "Worshipping Area" and "Disposal Valley"; "the
  opening's first view"; the run tags.

## 60. ER-413: the DMA chain buffer kept between transfers (ER-359 follow-up 1) (Tue 8 - Wed 9 Dec 2026)

Written by ER-413 (Opus 5.5, medium, Ultracode off), Tue 8 Dec 2026, 23:20 to 23:40, and Wed 9 Dec, 12:21 to 12:45 Eastern, in ER-359's session; LuciDin drove
the live runs (Wed 12:26 and 12:28).
Question (handoff ER-413): spike 59 found about 2.0 ms per frame in Worshipping Area spent growing a fresh
`std::vector` for every source-chain DMA transfer; keep the buffer between transfers with the same bytes in the same
order, the original path behind a switch.

**Short answer: the game thread takes 1.81 ms per frame less in Worshipping Area (estimate -1.0 to -2.0: confirmed),
the same bytes.** The area still runs at 30-36 FPS (game thread 15.9 ms against about 14 for a steady 60); ER-370 and
ER-379 are next (spike 59.4). Live check: 262,144 transfers (8.3 GB) compared, 0 mismatches. Patch 45 (`er413_dma_chain_pool.patch`), switch `PS2X_DMA_CHAIN_POOL` (unset or `1`
= pooled, default; `0` = the original code; `check` = pooled plus a fresh buffer built the original way beside it,
compared at every transfer). `game_build` holds patches 1-45 as shipped.

### 60.1 The change (patch 45; `ps2xRuntime/src/lib/ps2_memory.cpp` only)

- **Before:** `PS2Memory::writeIORegister`, on a source-chain start (`CHCR` mode 1), declared `std::vector<uint8_t>
  chainBuf;`, appended every tag's payload (and with TTE the tag's upper 64 bits) with `insert`, moved the vector into
  a `PendingTransfer`, and `processPendingTransfers` handed the bytes to the GIF / VIF0 / VIF1 and then destroyed them
  (`m_pending*Transfers.clear()`). In the check run below the transfers average about 155 KB, so each one grew through
  repeated reallocations with a copy each (spike 59: `memmove`, `memchr` and heap frees under
  `_Insert_counted_range`).
- **After:** `chainBuf` comes from a per-thread pool (`er413::take()`: the last pooled vector, `clear()`ed, its
  capacity kept); the same `insert` calls fill it; it travels in the `PendingTransfer` as before; just before each of
  the three `clear()` calls in `processPendingTransfers` every transfer's `chainData` goes back to the pool
  (`er413::give()`: at most 32 buffers of at most 8 MiB each; others are freed as before). The pool is per thread, so a buffer taken on one thread and given back on another joins the giver's pool (harmless); the worst case is 32 x 8 MiB per thread that processes transfers. A chain with no data gives
  its unused buffer back at once.
- **Why the result is the same:** the buffer's contents are exactly the bytes appended after `clear()`, in the same
  order, from the same addresses; only where they are stored and whether the storage is new changes. No header
  changes (the pool is file-local in `ps2_memory.cpp`), so none of the 3,610 generated EE files rebuilds.
- The switch is read once and printed: `[er413] DMA chain buffer: pooled` (or `original`, `pooled, check mode`). Check
  mode prints a line at any mismatch, a total every 16,384 transfers and at exit.

### 60.2 Proofs

| Proof | Result |
|---|---|
| VU1 replays (`er139_vu1_replay`, 13 captures, rebuilt with the patch) | **0 differences** in each (state, data, packets); every run translated and ended |
| GS replay matrix, the Software rows (`er142_gs_replay` rebuilt; every capture on E: x `PS2X_GS_THREAD` 0 / 1 / check) | 135 replays: **129 of 129 with an ER-364 reference identical** (end-VRAM SHA-256 and presented-frames digest); ER-316's two newer captures equal across the three thread modes; check mode 0 mismatches |
| Headless check run K1 (`PS2X_DMA_CHAIN_POOL=check`, Software, no pad, 100 s: logos, FMV, title, attract) | **16,384 transfers compared, 2,547,506,816 bytes, 0 mismatches** (the last total before the run's timer closed it) |
| Planted error (the pool hands out a buffer without `clear()`), the same headless check | caught at the second transfer; 988 mismatch lines in 45 s |

The two replay tools run none of the changed code path in a way that could differ (the VU1 replay feeds VU1 runs, the
GS replay GS packets), as for ER-273; they were rebuilt and run anyway because they link the changed library. The
Hardware half of the GS matrix was not run (no changed code on its path; the GPU stayed idle for the proofs). The
watchdog was proven on a planted line before each headless run.

### 60.3 Live (Wed 9 Dec 2026; LuciDin drove; card 1 save by Worshipping Area; Hardware HF; watchdog proven before each launch)

| Run | Start | Exe and switch | Result |
|---|---|---|---|
| L1 | 12:22 | **not valid**: the planted-error exe (60.5) | black screen, 3,044 mismatches; closed after about 45 s |
| L2 | 12:26 | final exe, `PS2X_DMA_CHAIN_POOL=check` | picture normal; **262,144 transfers compared, 8,268,446,928 bytes, 0 mismatches** at the last total (the exit total did not print when the window was closed); Worshipping Area 30 FPS in check mode |
| AB | 12:28 | the A / B exe, `PS2X_ER413_AB=4` | pooled and original alternating every 4 s while LuciDin stood in Worshipping Area (85-163 s); other programs 6% of the machine |

A / B in Worshipping Area (each `[fps]` line takes the mode of the last switch; the first line after a switch is dropped;
"paired" sets each pooled stretch against the mean of the original stretches either side; standard error, 9 pairs):

| | Pooled | Original | Paired difference |
|---|---|---|---|
| game thread ms per frame | 15.90 | 17.80 | **-1.81** (0.08; -2.05 to -1.49) |
| FPS | 34.0 | 30.0 | +3.6 (0.5) |
| GS thread ms per frame | 10.04 | 10.20 | -0.08 (0.08) |

The 4 s pattern shows plainly in the log (30 FPS at 17.6-18.0 ms, then 33-36 FPS at 15.6-16.3 ms, and so on). The
game thread's CPU per second stays the same (about 535 ms), so the frames it finishes per second rise.

### 60.4 Files

- Recomp: `patches/er413_dma_chain_pool.patch` (patch 45, after 44, SHA-1 c698d2c5; `patch -p1 --binary`, CRLF;
  before tree + patch = `game_build` byte for byte), its row in `patches/README.md`, the switch in `README.md`, this
  section.
- `game_build`: patches 1-45 as shipped (no planted or A / B code: no `PLANT` / `ER413AB` in the source, no `er413ab`
  string in the exe; rebuilt Wed 12:23, headless check K2 0 mismatches).
- Outside git, `C:\rs\recomp\work_er413`: `scripts\` (`edit.py`, `edit_ab.py`, `make_patch.py`, `replay_vu1.sh`,
  `matrix_sw.sh`, `cmp_matrix.py`, the live scripts), `pre\` (the file and exe before), `a\`, `b\`, `applytest\`,
  `bin\` (the final runner and replay tools), `abdir\` (the A / B exe), `plant\` (the planted-error exe), `logs\`
  (builds, replays, matrix, K0 / K1 / KP), `matrix_sw.txt`.

### 60.5 My build slip (Tue 23:27 to Wed 12:23)

After the planted-error build I restored the source with `cp -p`, which kept the restored file's older time stamp, so
ninja did not recompile it and `game_build`'s exe stayed the planted one (the "rebuild" printed `BUILD_OK` with nothing
built). The Tuesday commit's line "game_build holds patches 1-45 as shipped" was true of the source and the patch, not
of the exe. Run L1 showed it (black screen, mismatches from the second transfer, as in KP). Fixed by touching the source
and rebuilding (`ps2_memory.cpp.obj` rebuilt), then checked headless before L2: the final exe (K2) and the A / B exe
(K3, built before the plant) both 0 mismatches. The replay tools and the matrix used builds from before the plant. Lesson:
after a restore, check that the build log names the object.

### 60.6 Not verified / Unconfirmed / Unofficial

- **Not verified**: other places live (the gain should scale with the size of the chain transfers); Software live with
  a pad; the exit total of the live check (the window close skipped it); the pool's memory high
  water mark in a long session (bounded by 32 x 8 MiB per thread by construction, not measured).
- **Unconfirmed**: one A / B run (9 pairs); the 155 KB average (one headless run of logos, FMV and title).
- **Unofficial**: the switch name and the `er413` names.

## 61. ER-370: fewer ring publications, the same commands (ER-273 follow-up a) (Wed 9 Dec 2026)

Written by ER-370 (Opus 5.5, high, Ultracode off), Wed 9 Dec 2026, 13:04 to 13:52 Eastern; LuciDin drove the live runs
(13:37 and 13:43). Question (handoff ER-370): `Worker::commit` publishes every ring record with a seq_cst store and a
look at the GS thread's sleeping flag (ER-231's wake handshake); in Worshipping Area that was about 1.5 ms of the game
thread's 15.9 ms (spike 59, sampler share). Publish in batches with the handshake kept exact, the same commands in the
same order, the original path behind a switch.

**Short answer: the game thread takes 0.52 ms per frame less in Worshipping Area (paired A / B, standard error 0.08;
estimate -0.5 to -1.2: at its low end), the GS thread 0.62 ms less, the same records in the same order.** About 13
records go out per publication instead of one. The area still runs at 30-36 FPS (game thread about 15.9 ms with the
change against about 14 for a steady 60); ER-379 is next. Patch 46 (`er370_ring_publish.patch`), switch
`PS2X_GS_PUBLISH` (unset or `1` = batched, the default; `0` = the original, one publication per record; `check` =
batched, plus a per-record check on the GS thread). `game_build` holds patches 1-46 as shipped.

### 61.1 The change (patch 46)

Files: `ps2xRuntime/include/runtime/gs/er141_gs_thread.h`, `ps2xRuntime/src/lib/gs/er141_gs_thread.cpp`, and one line
in `ps2xRuntime/src/lib/gs/gs_frontend.cpp`. Only those two `.cpp` files include the header, so none of the 3,610
generated EE files rebuilds.

- **Before:** every `commit()` stored the new write position into `m_published` (seq_cst), then looked at
  `m_workerSleeping` and, if the GS thread slept and 16 / 256 KiB were queued or the record was a VBlank tick, woke it.
  Every `beginRaw()` loaded the GS thread's read position `m_read` for the space test, and every `begin()` loaded it
  again for the lag test. The ring indices, the flags and the producer's own fields shared cache lines with what the
  GS thread writes after every record.
- **After (batched):** `commit()` writes the record as before and stores the position after it in `m_committed`
  (a release store, no fence); it publishes (`publishNow()`: the same seq_cst store and the same wake check as the
  original commit) only when 4 KiB are unpublished or the record is a VBlank tick. Everything else publishes on its own:
  `publish()` (new; `beSync` calls it after its sync record: FINISH, readbacks, presentation, reset), `waitConsumed()`
  publishes `m_committed` before it waits if its target is not yet published (so every drain, readback, the
  presenter's latch, the space and lag waits; it may run on a thread that does not hold the GS lock, the presenter
  after releasing it, so it raises `m_published` with a compare-exchange and never lowers it), and `stop()` waits for
  everything committed before it ends the thread. The space and lag tests use the read position as last loaded,
  which is never above the real one, and reload it before deciding to wait, so they make the original's decisions.
  The groups (read-only, producer, published position with the flags, read position with the wake target, the rest)
  now sit on separate cache lines (`alignas(64)`).
- **The wake handshake:** unchanged in form: each publication is the original commit's store-then-look, and a waiter
  still stores its kick and then looks at the sleeping flag, against the GS thread's store-flag-then-look; one side
  always sees the other. A waiter publishes before its kick, so the GS thread never sleeps on work someone waits for.
  What changes is only when a sleeping GS thread is woken: at most one batch later than before (the batch is capped
  at the wake threshold). The GS thread's own loop is unchanged.
- **Why the result is the same:** the ring bytes are written exactly as before; the GS thread executes records only
  up to a published position, and every published position is the end of a complete commit; the records, their order
  and their contents are the original's. With `PS2X_GS_PUBLISH=0` every line of the old producer code runs as before
  (the layout change applies to both).
- **Check mode** (`PS2X_GS_PUBLISH=check`): at commit the producer stamps each record header's spare field with a
  32-bit digest of the record's sequence number, command, size and payload; the GS thread recomputes it before it
  executes the record (a record seen too early, twice, out of order or torn shows as a mismatch); a total every
  1,048,576 records and at stop. A wait for a position no commit has reached (never expected) prints a line in every
  mode.
- Log lines: `[er370] ring publication: batched, every 4 KiB and at ticks, syncs and waits` at start; `[er370] stop:
  ..., records N, publications P (by waiters W)` at a clean stop.

### 61.2 Proofs

| Proof | Result |
|---|---|
| VU1 replays (`er139_vu1_replay`, 13 captures, rebuilt with the patch) | **0 differences** in each; every run translated and ended |
| GS replay matrix, Software half (45 captures x GS thread 0 / 1 / check, plus thread 1 / check with `PS2X_GS_PUBLISH=0` and `=check`; 315 replays) | **301 of 301 with an ER-364 reference identical** (end-VRAM SHA-256 and presented-frames digest); ER-316's two newer captures (14 rows) agree across all modes; GS thread check 0 mismatches; publish check 1,479,798 records, 0 mismatches |
| GS replay matrix, Hardware half (the same 315 settings with Hardware HF, one replay at a time, watchdog proven at 13:28:54 and alive) | **315 of 315 equal to Software**; publish check 1,479,798 records, 0 mismatches; exit code 1 on 11 captures and latch 1 on `gs_20261128_145024_2` in every mode, the original included, as in ER-316's matrix |
| Planted error (a record published right after its header, before its payload and digest), `PS2X_GS_PUBLISH=check`, 3 captures | caught in all 3 (1, 1 and 407 mismatches: a race, so the count varies) |
| Live check L1 (`PS2X_GS_PUBLISH=check` + `PS2X_GS_THREAD=check`, Hardware HF, card 1 save, Worshipping Area) | **90,177,536 records compared, 0 mismatches**; GS thread check 10,030 presented frames, 12,600 VRAM + state compares, 2,570 returned values, 0 mismatches; picture normal (about 20 FPS in check mode) |
| Headless check K1 (final `game_build` exe, Software, no pad, `PS2X_GS_PUBLISH=check`, 100 s) | 4,194,304 records compared, 0 mismatches |

Publications in the matrix's default thread-1 rows: 739,899 records in 57,953 publications (12.8 records per
publication; 4-10 of them per replay by waiters).

### 61.3 Live (Wed 9 Dec 2026; LuciDin drove; card 1 save by Worshipping Area; Hardware HF; watchdog proven before each launch)

| Run | Start | Exe and switch | Result |
|---|---|---|---|
| L1 | 13:37 | final exe, `PS2X_GS_PUBLISH=check`, `PS2X_GS_THREAD=check` | 0 mismatches (61.2); window closed by hand at about 220 s, so the stop totals did not print |
| AB (first try) | 13:43 | the A / B exe | **not valid**: exited at once (I had copied the exe without its DLLs); no frame ran |
| AB | 13:43:52 | the A / B exe, `PS2X_ER370_AB=4` | batched and original alternating every 4 s while LuciDin stood in Worshipping Area (about 42-131 s); window closed by hand at about 131 s |

A / B in Worshipping Area (as ER-413's: each `[fps]` line takes the mode of the last switch, the first line after a
switch is dropped, each batched stretch against the mean of the original stretches either side; standard error, 10
pairs):

| | Batched | Original | Paired difference |
|---|---|---|---|
| game thread ms per frame | 15.86 | 16.32 | **-0.52** (0.08; -1.06 to -0.15) |
| FPS | 35.0 | 32.0 | +3.2 (0.5) |
| GS thread ms per frame | 10.39 | 10.97 | -0.62 (0.08) |

Both arms of the A / B have the new cache-line layout, so its share is not in the -0.52; the old exe was not run
against it (an unpaired run would be too noisy to show it).

### 61.4 Files

- Recomp: `patches/er370_ring_publish.patch` (patch 46, after 45, SHA-1 8a15221f; `patch -p1 --binary`, CRLF content;
  before tree + patch = `game_build` byte for byte), its row in `patches/README.md`, the switch in `README.md`, this
  section.
- `game_build`: patches 1-46 as shipped (no `PLANT` / `ER370AB` in the sources, no `er370ab` string in the exe; rebuilt
  13:28 after the variants, the build log naming both objects; headless check K1 0 mismatches).
- Outside git, `C:\rs\recomp\work_er370`: `scripts\` (`install.py`, `variant.py`, `make_patch.py`, `replay_vu1.sh`,
  `matrix_sw.sh`, `cmp_matrix.py`, `gpu_matrix.sh`, `gpudog.ps1`, `goplay.ps1`, `run_play.ps1`, `watchdog.ps1`, `ab.py`,
  this script), `pre\` (the three files and the exe before), `src\` (LF working copies), `a\`, `b\`, `applytest\`,
  `bin\`, `abdir\` (the A / B exe with its DLLs), `plant\`, `logs\`, `matrix_sw.txt`, `matrix_hw.txt`.

### 61.5 Not verified / Unconfirmed / Unofficial

- **Not verified**: the cache-line layout's own share; other places live; Software live with a pad; the stop totals
  live (the window close skips them); batches other than 4 KiB (`PS2X_GS_PUBLISH_KIB`); whether the unpublished tail
  (under 4 KiB) left when the game thread goes idle before a VBlank costs the GS thread anything (no publication was
  added at the EE's waits; the next tick, sync or presentation publishes it).
- **Unconfirmed**: one A / B run (10 pairs); why the commit cost what it did (a seq_cst store is a locked exchange that
  waits for every earlier store, here the record's own bytes, and its cache line moved between the two threads at
  every record: a reading, not measured).
- **Kept as it was (seen, not changed)**: ER-231's wake check can miss a VBlank-tick record when the GS thread is just
  going to sleep (the producer looks at the flag before the GS thread sets it, the GS thread sees the record but not the
  urgent mark); it then sleeps until the next wake. The batched path keeps this exactly; it only affects when the lag
  bookkeeping runs.
- **Unofficial**: the switch names and the `er370` names.

## 62. ER-379: the tight VU1 path, part 2: state in locals, bookkeeping at the exits, MAC where it is read (ER-365's build card 3) (Wed 9 Dec 2026)

Written by ER-379 (Opus 5.5, high, Ultracode off), Wed 9 Dec 2026, 13:52 to 17:37 Eastern, in ER-370's session; LuciDin drove
the live runs (check runs 14:56 and 16:56, A / B 17:17). Question (design `vu1_recomp_design.md` 11.3 step 3, handoff ER-379):
keep the generated VU1 code's guest state in locals, write the scheduler bookkeeping only at the exits and compute MAC
only where it can be read, every result the same, behind a switch with the earlier paths kept.

**Short answer: the game thread takes 1.77 ms per frame less in Worshipping Area (paired A / B, standard error 0.08; estimate
-0.6 to -1.7), 15.49 -> 13.72 ms, 36.9 -> 40.0 FPS; offline the VU1 replays run 1.22-1.26x faster than ER-378's tight path.**
The area is now under the about 14 ms line on average but still does not hold 60 (62.6). Patch 47 (`er379_vu1_homes.patch`)
plus the generator: a fourth generated function per program, `runHomes`, switch `PS2X_VU1_HOMES` (unset or `1` = `runHomes`,
the default on LuciDin's yes of Wed 9 Dec 2026, about 17:33; `0` = ER-378's `runTight`). `runT<false>`, `runT<true>` and
`runTight` are generated byte for byte as before and compile to the same code. `game_build` holds patches 1-47 as shipped.

### 62.1 The change

- **Generator** (`tools/recomp/vu1recomp/gen.py`): `runHomes` comes from a second walk of the program (`Gen(sink=True)`):
  - **value homes**: every guest register the body touches (VF, VI, ACC, Q, P, I, R, MAC, clip, status) is a local loaded
    at entry and written back at every exit that hands the state over (each bail-out stub; the run end before `c.flush()`);
    nothing called during a run reads them (section 11.2's grep, settled by check mode);
  - **bookkeeping carried to the exits**: a block's ready cycles, latest-write marks, branch backup and last upper word
    travel in the walk's state (`St.bk`, offsets relative to the base, part of the specialisation key) to the next block,
    whose exits write them unless it rewrites them first; a block end writes only what was carried and not rewritten. The
    loop bodies rewrite the same entries every pass, so the carried set is the same at each loop head: the same 9 / 7
    specialisations as before, and the steady loop passes write no bookkeeping (100 stores per pass before; the first
    pass writes the 16 entries it does not rewrite). At the second XGKICK's wait (a run-time base move) everything is written;
  - **MAC liveness**: a MAC commit stays only if it is the last before an exit or a flag read; an FMAC computes MAC only if
    its flag entry is pending at an exit or its commit stays. Kept: 10 of 166 commits and 15 of 166 MAC words in 0x1000,
    6 of 156 and 7 of 156 in 0x2000.
- **Runtime** (patch 47): the switch (`vu1rc::homesPath()`, `[er258]` summary and `er139_vu1_replay` print `homes`),
  `vu1t::fmac<..., kMac>` (false: MAC not written) and its test in `ps2_vu1_fast_tests.cpp` (both forms on every case: the
  result, status and sticky bits from `kMac = false`, MAC from `true`, the output spoilt if the two forms differ).
- Why the result is the same: the operations, their order and the walk are runT<true>'s; the locals are stored back before
  anything else can read them; every bookkeeping value written at an exit is the value the per-block writes would have
  left there; a MAC is dropped only where no exit or flag read can see it.
- Not built: the design's by-value `vu1f` forms (the homes are local arrays the flattened helpers read in place).

### 62.2 Offline timing (replay, ms per frame, medians of 3 rounds of 9 passes; one pinned core, quiet machine)

`runTight` = ER-378's path (base); `+ homes` = value homes only; `+ carried` = with the carried bookkeeping; `runHomes` =
with MAC liveness, the shipped text (its body was checked equal to the generated file in `game_build`). Columns from three
timing runs (base measured in each; the base of the last run is shown).

| Capture | `runTight` | + homes | + carried (run 2) | + carried (run 3) | `runHomes` | Factor |
|---|---|---|---|---|---|---|
| vu1_20261126_163429_1 | 1.42 | 1.25 | 1.17 | 1.18 | **1.17** | 1.22x |
| vu1_20261126_163454_2 | 3.39 | 3.00 | 2.78 | 2.81 | **2.79** | 1.22x |
| vu1_20261126_163524_3 | 3.40 | 2.99 | 2.79 | 2.80 | **2.79** | 1.22x |
| vu1_20261126_164622_1 | 5.55 | 4.83 | 4.54 | 4.54 | **4.50** | 1.23x |
| vu1_20261128_041758_1 | 1.67 | 1.46 | 1.36 | 1.37 | **1.36** | 1.23x |
| vu1_20261128_041813_2 | 3.76 | 3.30 | 3.08 | 3.09 | **3.07** | 1.23x |
| vu1_20261128_041821_3 | 3.77 | 3.33 | 3.09 | 3.09 | **3.08** | 1.23x |
| vu1_20261128_042144_1 | 4.98 | 4.38 | 4.06 | 4.06 | **4.01** | 1.24x |
| vu1_20261128_042203_2 | 4.99 | 4.36 | 4.05 | 4.07 | **4.04** | 1.23x |
| vu1_20261128_042246_3 | 5.01 | 4.37 | 4.05 | 4.07 | **4.07** | 1.23x |
| vu1_20261128_142733_1 | 5.05 | 4.39 | 4.12 | 4.15 | **4.10** | 1.23x |
| vu1_20261128_142743_2 | 5.04 | 4.41 | 4.08 | 4.08 | **4.11** | 1.23x |
| vu1_20261128_142805_3 | 4.46 | 3.88 | 3.58 | 3.56 | **3.54** | 1.26x |

Value homes alone: 1.13-1.15x; the carried bookkeeping about 7% more; MAC liveness 0-1% (a MAC word is one instruction
in `vu1t::fmac`).

### 62.3 The compiled code (game flags, `dumpbin /disasm`)

| Program 0x1000 | `runTight` | `runHomes` |
|---|---|---|
| whole function, instructions / calls | 32,632 / 110 | 32,460 / 108 |
| vertex loop, instructions per pass (between the loop's budget tests) | 3,122-3,127 | **2,315-2,347** (first pass 3,088) |
| vertex loop pass: calls / stack references / stores (`runHomes`) | - | 0 / 411-429 / 122-131 |

Program 0x2000: `runTight` 26,839, `runHomes` 25,347 instructions. More stack references (the homes are on the stack, no
longer behind the `s` pointer), fewer instructions: no reloads after data-memory stores, no bookkeeping stores in the
loop. `runT<false>`, `runT<true>` and `runTight` identical instruction for instruction to the build before, in both programs.

### 62.4 Proofs

| Proof | Result |
|---|---|
| 13 VU1 captures: `PS2X_VU1_HOMES` 1 (3 passes), unset, 0; `PS2X_VU1_TIGHT=0` with `PS2X_VU1_FAST` 1 / 0; `PS2X_VU1_FAST=0` | **0 differences**; every run translated and ended |
| The same in check mode (homes 1 / 0, tight 0 fast 1 / 0, `PS2X_VU1_BULK=0`, `PS2X_XGKICK_PATH=check` + `PS2X_SPEEDUPS=check`) | 129,559 runs compared per sweep, **0 mismatches, 0 bookkeeping-only**, 0 violations |
| `--budget` stops in check mode, 101 budgets (1-64, 97-1000, 1037-3975 every 113 cycles) | 13,085,459 runs compared, 8,817,920 budget bail-outs, **0 mismatches, 0 bookkeeping-only** |
| Forced bail-outs (`--debug-bail`): 10 seeds x 13 captures in mode 1 and check, then 600 seeds over 5 captures | **4,629,823 bail-outs, 0 differences, 0 mismatches, 0 bookkeeping-only; 606 of the 607 boundary stubs hit** (0x1000 317 of 317, 0x2000 289 of 290: one stub at 0x2318 never hit) |
| `--mutate`, 3 seeds, check mode | about 54,000 runs per seed stopped on a damaged packet, 0 mismatches |
| Helper tests, random (4 MXCSR modes) and exhaustive (`ER260_EXHAUSTIVE=1`) | 0 differences, the FMAC sweeps with both `kMac` forms (Add / Sub / Mul over 2^32 cases each, Madd / Msub 2^32 each); 57 of 58 tests pass, the one failure the known one (it fails with the GS thread on, with `PS2X_GS_PUBLISH` 0 or 1, and passes with `PS2X_GS_THREAD=0`, as in spike 58.3) |
| Planted errors (a throwaway copy of the generator): a carried entry one cycle late; one register left out of the write-back | both caught at once (thousands of mismatches and bookkeeping-only results) |
| Planted error: the block end not an exit for MAC liveness | **not caught by the replays** (62.5); caught by the text check below |
| MAC liveness text check (`maccheck.py`, new): `runHomes` against a reference generated with every MAC kept; at every exit the last MAC commit kept, no slot whose FMAC skipped its MAC read before it is written | shipped text **0 errors** (35 / 22 exits); the plant above 9 / 7 errors; a second plant (pending entries at a stub not counted) 2 errors |
| MAC poison build: every dropped commit writes `0xFFFFFFFF`, every FMAC that skips MAC leaves `0xFFFFFFFF` in its slot | 129,559 runs compared plainly and at three budgets: 0 mismatches |
| GS replay matrix, Software (45 captures x GS thread 0 / 1 / check) | 129 of 129 with an ER-364 reference identical, the two newer captures equal across modes |
| GS replay matrix, Hardware (the same 135, one replay at a time, watchdog proven 14:22:53) | **135 of 135 equal to Software**, check 0 mismatches (exit code 1 on 11 captures and latch 1 on one, in every mode, as in ER-316's and ER-370's matrices) |
| Live check C1 (`PS2X_VU1_RECOMP=check`, Hardware HF; logos, title, NEWGAME, both parts of the opening) | **2,097,152 runs compared, 0 mismatches, 0 bookkeeping-only** |
| Live check C2 (the same; CONTINUE from card 2: save room, cave corridor, a fight, a camera turn, the pause menu, the next area) | **4,587,520 runs compared, 0 mismatches, 0 bookkeeping-only** |
| Headless K2 (the final exe, Software, no pad, 100 s) | boots to the title, no error line (no VU1 program ran in those 100 s; the same code ran in C1 / C2) |

### 62.5 Why the MAC plant got past the replays

Check mode compares once, at the run's end. After a bail-out the interpreter finishes the run, and in both programs every
continuation commits further FMACs before it ends, so a wrong MAC at an exit is overwritten before anything compares it
(the poison build shows the same: even planted, it never reaches a compared state). The result the game can see does not
change either, but section 11.2 asks the state at every exit to be exact, so the text check (62.4) proves the MAC part
of it directly.

### 62.6 Live A / B (Wed 9 Dec 2026, 17:17; LuciDin stood in Worshipping Area, card 1 save; Hardware HF; other programs 8% of the machine)

The A / B exe (`PS2X_ER379_AB=4`, a temporary helper thread flipping `runHomes` / `runTight` every 4 s; never shipped):
25 pairs over 40-246 s, as ER-370's method.

| | `runHomes` | `runTight` | Paired difference |
|---|---|---|---|
| game thread ms per frame | 13.72 | 15.49 | **-1.77** (0.08; -2.45 to -0.89) |
| FPS | 40.0 | 36.9 | +4.6 (0.3) |
| GS thread ms per frame | 9.95 | 9.94 | -0.08 (0.07) |

The game thread's average is now under the about 14 ms a steady 60 needed by spike 59's rule, yet the area runs at 35-43
FPS. Reading (**Unconfirmed**): the frames vary (some still miss a VBlank), or something other than the game thread's own
work now sets the pace (a wait, the GPU); spike 59 measured averages only. A frame-time and wait measurement there is the
next step before more speed work (62.8).

### 62.7 Files and slips

- Recomp: `tools/recomp/vu1recomp/gen.py`, `tools/recomp/ER-139_vu1_recomp.md`, `docs/vu1_recomp_design.md` (5.1, 11.3 step 3),
  `patches/er379_vu1_homes.patch` (patch 47, after 46, SHA-1 ccb6a783; `patch -p1 --binary`, CRLF; before tree + patch =
  `game_build` byte for byte), its row in `patches/README.md`, the switch in `README.md`, this section; spike 61's end time
  corrected (13:52).
- `game_build`: patches 1-47 and the generated VU1 programs regenerated (`runHomes` added; `vu1_register.cpp` and `vu1gen.h`
  unchanged), no A / B code (no `ER379AB` in the source, no `er379ab` string in the exe).
- Outside git, `C:\rs\recomp\work_er379`: `scripts\` (the generator runs, `build_var.bat`, `timing.py`, `proofs379.sh`,
  `strip_tight.py`, `cmp_funcs.py`, `looppass.py`, `identity379.py`, `maccheck.py`, `edit_rt.py`, `variant_ab.py`,
  `make_patch.py`, the matrix and live scripts, this script), `pre\`, `gen_*` (generated sets), `obj_*`, `plant1`-`plant7`,
  `refmac\`, `bin\`, `abdir\`, `logs\`, `shots\`.
- **Slips:** (1) the Hardware matrix's first start ran a copy of the replay tool from `bin\`, away from the files beside it
  in `game_build`; its first replay timed out after 900 s with an empty log and the second grew to 4.7 GB before I stopped it
  (no driver event); rerun from `game_build`'s folder: 4 s per capture. (2) My edit scripts wrote four CRLF files as LF; the
  patch came out at 212 KB, which showed it; CRLF restored and rebuilt, every function of both generated programs compiled
  identically before and after, a check sweep (0 mismatches) and the tests (57 of 58) repeated on the rebuilt tools.

### 62.8 Not verified / Unconfirmed / Unofficial

- **Not verified**: one boundary stub of program 0x2000 (at 0x2318) in the forced bail-outs; MAC at an exit by the replays
  (62.5: the text check instead); Software live; places other than Worshipping Area, the opening and the first cave; why
  13.7 ms does not give 60 FPS (62.6).
- **Unconfirmed**: one A / B run (25 pairs); the per-pass counts (taken between the loop's budget tests in the listing).
- **Unofficial**: `runHomes`, `PS2X_VU1_HOMES`, value homes, carried bookkeeping, MAC liveness, `kMac`, the run tags.

## 63. ER-414: what binds Worshipping Area at 40 FPS and the opening's first view: frame times and waits (ER-359 follow-up 5, ER-379 follow-up 1) (Wed 9 Dec 2026)

Written by ER-414 (Opus 5.5, medium, Ultracode off), Wed 9 Dec 2026, 19:15 to 20:18 Eastern; LuciDin drove the live
run (20:05). Question (handoff ER-414): after patch 47 the game thread averages 13.7 ms per frame in Worshipping Area (the
game's name), under the about 14 ms line, yet the area shows 40 FPS with no resource full; and the NEWGAME opening's first
view shows 49-56. Measure the frame-time distribution and each frame's split (game thread, GS thread, GPU, waits) and name
the next lever. Reads only: `game_build` was not changed (its exe SHA-256 `a56826c3...44` before and after; the four
sources read for the counters at their MD5s).

**Short answer: Worshipping Area is bound by the GPU, through the StoreImage readback.** The GPU needs **16.6 ms per game
frame** there (ER-279's timestamps; nvidia-smi agrees: 69% busy at 40 FPS, about 17 ms per frame), as much as a whole
VBlank, so the area cannot hold 60 however fast the game thread gets. The pattern is a fixed three-VBlank cycle: one
frame fits (game CPU 13.9 ms, readback wait 0.3, 2.2 ms idle), the next one meets a GPU still busy with the frame before,
waits 3.1 ms at the readback (plus 1.4 ms draining the GS thread), runs 2.3 ms past the VBlank and is shown one VBlank
late; then the GPU catches up during 16 ms of idle. Frame lengths alternate 1, 2, 1, 2 VBlanks (49% / 50%), exactly
40 FPS. Because the game thread waits for the GPU at the readback, **game-thread cuts before the readback turn into more
waiting** while the GPU is behind: that is why ER-379's -1.77 ms gave +3 FPS, not 60. The opening's first view (57 FPS
here) and the beach after the opening (49 FPS; LuciDin's report in this run) are the same mechanism with less GPU
(13.3 and 13.8 ms per frame): the readback wait is 1-3 ms per frame and the frames that miss are those where it is
3-4 ms. **Next lever: ER-348 (the HF raster), -4.5 ms or more of GPU per frame in Worshipping Area (about -27%)**;
ER-254 (LTCG) helps only once the GPU has room.

### 63.1 Method

- **Counters exe, outside `game_build`** (`C:\rs\recomp\work_er414\bin\ps2EntryRunner.exe`): four sources copied from
  `game_build` into `work_er414\src` (`make_src.py`), the temporary header `er414_stats.h` added, compiled with
  `game_build`'s own compile lines into `work_er414\obj`, the four members swapped in a copy of `ps2_runtime.lib`
  (`lib /REMOVE`, then added), and the exe linked from `game_build`'s objects with the link rule's libraries
  (`build.bat`, `link.rsp`). Patches 1-47 as shipped otherwise.
- **One line per guest VBlank** (`PS2X_ER414_LOG`; written once a second): VBlank number and time; how late the
  VBlankStart was processed after its host deadline; whether DISPFB1 changed (a new game frame, as ER-347's `[fps]`);
  game-thread idle (in `EeScheduler::waitForEvent` and the pacing wait of `processDueDeadlines`); game-thread and
  GsThread CPU (`QueryThreadCycleTime` deltas over the measured TSC rate, 3,417.6 ticks per us); StoreImage readbacks
  (count, the drain that waits for the GS thread, the backend half that waits for the GPU's copy, as spike 50); the
  ring's space and lag waits; GPU busy (ER-279's per-command-buffer timestamps, summed when collected, so per VBlank
  it lags; summed over a stretch it is exact up to the edges); time in `VkHost::wait` on the game thread and on other
  threads.
- **Checks:** game CPU per frame from the counters against ER-347's `[fps]` `game_ms` over the same stretches: 13.97
  against 13.92 ms (Worshipping Area), 12.01 against 12.00 (the beach); GPU busy against nvidia-smi (63.3). A 70 s
  headless run (K1, Hardware, no pad) checked the log first (16.5 ms CPU per VBlank during the movie in both
  counters).
- **Runs:** the watchdog (ER-379's, its own folder) was proven on a planted `VK_ERROR_DEVICE_LOST` line before each
  launch (20:01:53, 20:05:32) and a fresh one ran alongside; no driver event, no `DEVICE_LOST`. One GPU job at a time.

| Run | Start | Kind | Route | Result |
|---|---|---|---|---|
| K1 | 20:01 | headless self-test, no pad | logos, movie, title, attract (70 s) | 4,515 VBlank lines; log checked |
| R1 | 20:05 | live (LuciDin), card 1 = his save (`boot\mc0`, not imported over), card 2 = `p.ps2`, Hardware HF, muted, console hidden, secondary monitor | Worshipping Area standing (54-103 s), walking (104-126), a cave (130-140), back to the title, NEWGAME, the opening (first view 204-214), the beach after it (379-408) | 25,071 VBlank lines; closed by the script at 420 s |

Stretch boundaries come from the `[fps]` log and 10 s screenshots (several screenshots of the beach came out black;
`PrintWindow` on the swapchain). The cave at 130-140 s is a reference (Unofficial label).

### 63.2 Frame lengths and the split per frame (R1; ms; medians unless stated)

| Stretch | FPS | Frames of 1 / 2 / 3+ VBlanks | Game CPU per frame | GS thread CPU per frame | **GPU per frame** | Readback GPU wait (all frames) | Frames with game busy > 16.7 ms |
|---|---|---|---|---|---|---|---|
| Worshipping Area, standing (54-86 s) | 39.8 | 49% / 50% / 0.1% | 13.97 | 10.04 | **16.60** | 0.83 (p90 3.63) | 558 of 1,272 |
| Worshipping Area, standing (92-103 s) | 39.9 | 50% / 50% / 0 | 13.87 | 9.89 | **16.38** | 1.37 | 133 of 438 |
| Worshipping Area, walking (104-126 s) | 55.4 | 92% / 8% / 0 | 10.22 | 6.48 | 12.17 | 0.42 (p90 3.38) | 18 of 1,218 |
| a cave (reference, 130-140 s) | 59.9 | 100% / 0 / 0 | 10.17 | 2.79 | 5.51 | 0.28 | 0 of 598 |
| the opening's first view (204-214 s) | 57.0 | 95% / 5% / 0 | 10.29 | 7.09 | 13.27 | 3.21 (p90 4.94) | 11 of 570 |
| the beach after the opening (379-408 s) | 49.2 | 83% / 17% / 0.3% | 12.01 | 8.05 | 13.83 | 0.94 (p90 3.34) | 75 of 1,425 |

Columns "per frame" are sums over the stretch divided by its frames; the readback columns are per-frame medians. Ring
waits were 0 everywhere. The time the game thread was busy but neither on CPU nor in a counted wait (preemption, locks)
was 0.0-0.1 ms per frame median (p90 under 0.7).

The VBlank intervals that end a frame, split into those that overran (no idle, and the next VBlank shows no new frame)
and those on time:

| Stretch | Overrun: game CPU + readback GPU wait + drain, then CPU past the VBlank | On time: game CPU + readback GPU wait + drain, idle left |
|---|---|---|
| Worshipping Area, standing | 644 x: 11.79 + **3.09** + 1.43, then 2.29 | 622 x: 13.86 + 0.33 + 0.05, idle 2.19 |
| Worshipping Area, walking | 100 x: 11.37 + **3.63** + 1.18, then 1.01 | 1,112 x: 10.02 + 0.91 + 0.07, idle 5.60 |
| the opening's first view | 29 x: 11.25 + **4.10** + 0.55, then 1.84 | 538 x: 10.14 + 2.75 + 0.11, idle 3.63 |
| the beach | 238 x: 11.89 + **2.92** + 1.29, then 0.76 | 1,154 x: 11.52 + 1.09 + 0.13, idle 3.77 |

Six VBlanks of Worshipping Area in a row (R1, t = 70.00-70.10 s; CPU and waits in ms):

| VBlank | New frame | Idle | Game CPU | Readback GPU wait | Drain | GPU collected |
|---|---|---|---|---|---|---|
| 4197 | yes | 2.9 | 13.5 | 0.28 | 0.03 | 14.9 |
| 4198 | yes | 0 | 12.8 | 3.14 | 0.63 | 12.0 |
| 4199 | no | 16.5 | 1.1 | - | - | 4.8 |
| 4200 | yes | 2.6 | 13.6 | 0.29 | 0.03 | 15.0 |
| 4201 | yes | 0 | 11.5 | 3.21 | 0.53 | 11.1 |
| 4202 | no | 15.8 | 2.3 | - | - | 5.8 |

### 63.3 What binds, measured

- **Worshipping Area: the GPU.** 16.6 ms of GPU per game frame (16.4 in the second stretch); nvidia-smi read 69% busy at
  40 FPS (17.4 ms per frame; clock 2,002-2,010 MHz, so not throttled). At 60 FPS that would be 100% of the GPU with no
  room for the gaps the readback sync leaves. The game thread meets it at the StoreImage readback (one per frame, as in
  spike 50): when the frame before has just been sent, the GPU is about 3 ms behind and the game thread waits for it.
- **The averages hid it:** the game thread's 13.9 ms per frame is the mean of 13.9 ms frames that fit and 11.8 + 3.1 +
  1.4 + 2.3 ms frames that do not; ER-359's and ER-379's figures (CPU per second over FPS) did not include the waits.
  The GS thread (10 ms per frame) and the ring are not the limit; the 1.4 ms drain in the overrun frames is the game
  thread waiting for the GS thread to finish the queued records before the readback.
- **The opening's first view and the beach: the readback latency, not the GPU's throughput.** The GPU needs 13.3 and
  13.8 ms per frame; most frames fit, the readback costs 2.75 ms (first view) or 1.1 ms (beach) on time, and a frame
  misses when the wait reaches 3-4 ms on top of 11-12 ms of game CPU. ER-359's reading for the first view (the game
  thread and the GPU partly in series at the readback) is now measured.
- **No CPU spikes bind:** on-time frames' game CPU is steady (Worshipping Area p10-p90 11.0-17.0 ms per frame with the
  1 / 2 split; the cave 9.9-10.4); one frame of 36 ms in 1,272.

### 63.4 The levers (estimates Unconfirmed until built)

| Rank | Lever | Worshipping Area | The opening's first view, the beach | Card |
|---|---|---|---|---|
| 1 | **ER-348: the HF raster's per-pixel work** (the HF tile raster was 10-13 ms of the opening's GPU per frame in spike 59's C1, sampled, so most of the 13-17 ms here) | needs the GPU from 16.6 to about 12 ms per frame (the walking stretch at 12.2 ms waits 0.9 ms on time and holds 55-60): **-4.5 ms, about -27%, a 1.4x faster raster**; then game CPU 13.9 + about 1 ms of wait is about 15 ms: 60, marginal | -1.5 to -2 ms of GPU per frame takes the readback wait under 1-2 ms: 60 likely | ER-348 (Opus, high) |
| 2 | **ER-254: LTCG** | -0.8 to -2.5 ms of game CPU (spike 50's estimate); while the GPU is behind, the part before the readback only becomes waiting; after rank 1 it is the margin under the about 14 ms line | small help now (game CPU 10-12 there) | ER-254 (Opus, medium; LuciDin's ruling) |
| 3 | **A readback change** (new, design first): read what the game asks without waiting for the whole GPU queue (the copy depends only on the draws that wrote its source; a second queue or a copy ordered right after them), the same bytes | does not help while the GPU needs 16.6 ms per frame | the 1-4 ms wait is the whole miss: could reach 60 without rank 1 if the source's last write is early in the frame (not known: which data the game reads back each frame was not looked at) | new design card |
| - | ER-370's batch size (ER-415), ring waits | ring waits are 0 | - | no gain here |

Order: ER-348 first (it is the only lever that can bring Worshipping Area to 60); ER-254 as the margin after it; the
readback design only if ER-348 leaves the opening or the beach short.

### 63.5 Files

- Recomp: this section; spike 62's end time corrected (17:37).
- Outside git, `C:\rs\recomp\work_er414`: `scripts\` (`make_src.py`, `build.bat`, `link.rsp`, `lst.bat`, `edit_run.py`,
  `goplay.ps1`, `run_play.ps1`, `load_play.ps1`, `watchdog.ps1`, `sheet.py`, `analyse.py`, `cycle.py`, `docs.py`),
  `src\` (the four counter sources and `include\er414_stats.h`), `pre\` (the four sources as read, their MD5s, the exe's
  SHA-256), `obj\`, `bin\` (the counters exe and its DLLs; never shipped), `logs\` (`build1.txt`, `R1_run.txt`,
  `R1_analysis.txt`, `R1_cycle.txt`, `live\` K1 and R1: stderr, stdout, `_fps.txt`, `_vb.txt`, `_load.csv`),
  `shots\`, `watchdog_*.txt`.
- `game_build`: untouched (exe SHA-256 the same before and after; the four sources at their MD5s).

### 63.6 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: every estimate in 63.4; that the HF raster is most of Worshipping Area's GPU time (from the opening's
  sampled profile, not measured here); that a readback change could be exact and early (not designed); the about 12 ms
  GPU threshold (from one walking stretch and the opening).
- **Not verified**: the GPU time split by command kind in Worshipping Area (no command profile run, to keep runs few);
  what the per-frame readback reads; the counters' own cost (one cycle-time query of two threads and a few atomics per
  VBlank, a file write once a second; the [fps] cross-check shows no visible change); Software; places other than these.
- **Unofficial**: "the opening's first view", "the beach after the opening", "a cave", the run tags, the `er414` names.

## 64. ER-418: a second build tree for the port (Fri 11 Dec 2026)

Written by ER-418 (Opus 5.5, medium, Ultracode off), Fri 11 Dec 2026, 04:46 to about 04:57 and 10:19 to 10:37 Eastern (the
card waited for LuciDin's FFmpeg answer in between). Question (DISP-13, LuciDin's yes of Fri 11 Dec): make
`C:\rs\recomp\game_build2`, a second, fully independent build tree of the game from the same sources and patches 1-47 as
`game_build`, so that two port cards (next week the sound cards beside the speed and input cards) can build and test at
once; `game_build` must not change.

**Short answer: `game_build2` builds and boots and is the same program as `game_build`'s sources describe.** Its 3,980
source files are byte-identical to `game_build`'s, its CMake cache equal but for the tree path, and its 280 objects
equal section by section once the path-derived names are set aside. Its exe is not byte-identical to `game_build`'s
(the build embeds the tree's path and links incrementally); two deterministic relinks of both trees' objects differ in
168 bytes, all path-derived names and content hashes, with `.text` identical. A headless boot of each exe on the same
boot copy gives the same log lines. **One finding:** `game_build`'s exe still carries ER-335's temporary autostart
diagnostic in `ps2_pad.cpp.obj`, an object ninja does not see as out of date (64.4); `game_build2`'s does not.
`game_build` was not changed (exe SHA-256 `a56826c3...44` before and after, every source file the same).

### 64.1 How `game_build` is made

- A clone of `C:\rs\recomp\PS2Recomp` (itself a clone of upstream) at **e563698**, with patches 1-47 applied in the
  working tree (`git status`: 35 changed files, the patches' new files untracked; no commits on top).
- The generated game C++ is not in git: 3,609 `ps2xRuntime\src\runner\*.cpp` (plus the tracked, regenerated
  `register_functions.cpp`) and `include\ps2_recompiled_functions.h` / `ps2_recompiled_stubs.h` from
  `ps2_recomp.exe` (spike 6, step 6); the 5 VU1 programs in `src\runner_vu1`, regenerated by every `build_game.bat`.
- Configured by `tools\recomp\build_game.bat` (Ninja, RelWithDebInfo, `PS2X_RUNTIME_OB2=ON`, studio / tests /
  analyzer / recompiler off; raylib, imgui and rlImGui from `C:\rs\recomp\PS2Recomp\out\rel\_deps`) plus, from ER-277's
  `build_er277.bat`, the Vulkan headers, volk and glslang from `C:\rs\recomp\work_er277\deps`. Not LTCG, not AVX2
  (`PS2X_RUNTIME_LTCG` / `_AVX2` OFF), linked `/INCREMENTAL` (CMake's RelWithDebInfo default).
- FFmpeg comes from CMake: an ExternalProject downloads `ffmpeg-n7.1-241205-lgpl-amd64-shared.zip` (35.2 MB, GitHub
  System233/ffmpeg-msvc-prebuilt) into the build folder; it has no `URL_HASH`, so CMake downloads it again in any new
  build folder, even with the zip present.

### 64.2 Making `game_build2` (Fri 11 Dec 2026)

1. Free space 348 GB on C:. `game_build`'s baseline written first: exe SHA-256, the SHA-256 of all 3,980 files outside
   `out` and `.git`, the SHA-256 of `git diff HEAD`, and the boot folder's 72 files.
2. `git clone --no-hardlinks C:/rs/recomp/PS2Recomp`, checkout e563698, then patches 1-47 in the order of
   `patches/README.md` by its method (`git apply --ignore-whitespace` for the files with `index` lines, MSYS2
   `patch -p1 --binary` for the others; script `apply_all.py`). All 47 applied. Four of them (14, 21, 38, 40) failed at
   first on `ps2_runtime.cpp` only, "different line endings": the clone's copy is CRLF after patches 1-13, but those
   four patches' hunks for it are LF, because `game_build`'s copy is LF (ER-110 saw the LF copy). Converting that file to
   LF before applying the hunk reproduces `game_build`'s copy.
3. Compared with `game_build`: 363 files identical, none different, none extra; the only files missing were the
   3,616 generated files and `register_functions.cpp`. Those were copied from `game_build` (game-derived, outside
   git). After that **all 3,980 source files are byte-identical**. The VU1 programs regenerated by `build_game2.bat`
   are identical to `game_build`'s.
4. Boot files: `C:\rs\recomp\boot` copied to `C:\rs\recomp\boot2` (`cp -rp`, 72 files, all SHA-256 equal); the game
   finds its cards beside the ELF (`<elf dir>\mc0`, `mc1`), so `boot2` gives tree 2 its own cards. `boot` was only read.
5. Configure with `build_game2.bat`'s options (`build_game.bat`'s plus the three ER-277 sources): the CMake cache,
   internal entries included, is equal to `game_build`'s once `game_build2` is read as `game_build`.
6. FFmpeg (LuciDin's choice: seed, no download): `game_build`'s extracted `ffmpeg_external` folder (106 MB) copied into
   the new build folder and the eight empty step stamps created after configure; because a fresh tree has no
   `.ninja_log`, ninja would still run the steps ("command line not found in log"), so the `mkdir` and `download`
   steps were entered in a new `.ninja_log` with ninja's own command hash (MurmurHash64A, checked against a hash in
   `game_build`'s log; script `ninja_seed.py`). The build ran with `http(s)_proxy` set to a closed local port as a
   guard; its log shows no download step.
7. Build: `build_game2.bat` (`-j 4`), 10:22 to 10:26, 310 steps, `BUILD_OK`, no error.

Size: `game_build2` 1.29 GB (sources and `.git` about 90 MB, `out\game` the rest; `game_build` is 4.6 GB because of
its extra build folders), `boot2` 1.31 GB; `work_er418` 0.56 GB (mostly the two relinked exes and their PDBs).

### 64.3 Proof

| Check | Result |
|---|---|
| Source files outside `out` / `.git` | 3,980 of 3,980 byte-identical (SHA-256 lists) |
| CMake cache | equal, internal entries included, once the tree path is normalised |
| Exe SHA-256 | `game_build` `a56826c3...04344` (40,197,120 bytes); `game_build2` `7bc5b7fd...5d203` (40,194,048 bytes): not identical, as expected (path-derived names, PDB path, incremental link) |
| 280 objects of `out\game` | 0 byte-identical (every object holds the tree path in `.debug$S`); 155 equal in every non-debug section; 121 more equal once three path-derived names are normalised: the anonymous-namespace hash `?A0x<8 hex>` (MSVC takes it from the source path; RTTI names in `.data$r` / `.data$rs`, symbol names), the PCH symbol `__@@_PchSym_@00@...` in `.drectve` (it spells the PCH object's path), and the string table; symbol tables equal symbol by symbol (name, value, section, type, class). The 4 left are CMake's LTO probe objects (never linked). **One object differs in code: `ps2_pad.cpp.obj` (64.4).** Scripts `cmp_obj.py`, `classify.py`, `symcmp.py` |
| Deterministic relinks (`/INCREMENTAL:NO /Brepro`, otherwise CMake's link line; A = `game_build2`'s objects and libraries, B = `game_build`'s with `ps2_pad.cpp.obj` swapped for the shipped one in a copy of `ps2_runtime.lib`; outputs in `work_er418\relink`, nothing written in `game_build`) | equal size (40,193,536), equal section table, **168 bytes differ**: 100 in `.data` (13 RTTI names with an anonymous-namespace hash), 64 in `.rdata` and 4 in the headers (the `/Brepro` time stamp and the PDB GUID, both content hashes); `.text` identical. Script `pecmp.py` |
| Headless boots, Software, no pad, muted, console hidden, 70 s, on `boot2`, no card import: K1 `game_build2`'s exe (10:30), K0 `game_build`'s exe (10:32) | logos, movie, title, attract; **stderr (95 lines) and stdout identical** but for millisecond figures (stdout compared to 2,000 characters a line; the memory-card line grows with time); the same start-up lines as ER-379's K2 (`[er258]` ... `[er370]`), no error line; frames, latches and presents median 60 in both |
| `game_build` after the card | exe SHA-256 `a56826c3...04344` unchanged; no file in it newer than the baseline; `boot` unchanged (72 SHA-256 equal) |

### 64.4 The stale `ps2_pad.cpp.obj` in `game_build`

`game_build\out\game\...\ps2_pad.cpp.obj` (223,451 bytes, 4 Dec 04:20) is newer than its source (3 Dec 20:42) but was
not compiled from it: it holds ER-335's temporary diagnostic (`work_er335\scripts\er335_autostart.py`: with
`PS2X_ER335_AUTOSTART=<ms>,...` and `PS2X_NO_PAD_INPUT=1` it presses Start on pad 1 at those times and logs
`[er335] auto Start ...`), which is not in the shipped source or in any patch. The string `PS2X_ER335_AUTOSTART` is
in `game_build`'s exe and `ps2_runtime.lib`, not in `game_build2`'s. Ninja will not rebuild the object until the
source's time stamp changes (the spike 60.5 pattern). By reading the diagnostic, it changes nothing unless
`PS2X_ER335_AUTOSTART` is set (the K0 / K1 logs agree), but `game_build`'s exe is not exactly "patches 1-47 as
shipped". Not fixed here: `game_build` belongs to ER-348; the fix is to touch `game_build\ps2xRuntime\src\lib\ps2_pad.cpp`
and rebuild (the build log must name `ps2_pad.cpp.obj`). Checked only for the objects of `out\game`; `game_build`'s
other build folders (`out\neg`, `out\recomp`, the `vu1_*` variants) were not compared.

### 64.5 Using two trees

The paths, what each tree owns, how a new patch reaches both trees and the rules across them are in `README.md`,
"Two build trees". New: `tools/recomp/build_game2.bat` (`build_game.bat` for tree 2, with the ER-277 sources and
target arguments) and `run_live.ps1 -Boot <folder>` (default `C:\rs\recomp\boot`, unchanged). The other
`build_*.bat` target scripts configure as `build_game.bat` does, so `build_game2.bat <target>` builds their targets in
tree 2; `build_er276_tests.bat` compiles by hand against `game_build`'s paths and has no tree-2 version yet.

### 64.6 Files

- Recomp: this section, `README.md` ("Two build trees", the Layout row), `tools/recomp/build_game2.bat`,
  `tools/recomp/run_live.ps1` (`-Boot`).
- Outside git: `C:\rs\recomp\game_build2` (the tree), `C:\rs\recomp\boot2` (its boot files and cards, game data);
  `C:\rs\recomp\work_er418`: `scripts\` (`apply_all.py`, `configure_only.bat`, `dryrun.bat`, `ninja_cmds.bat`,
  `ninja_seed.py`, `build_guarded.bat`, `cmp_obj.py`, `classify.py`, `symcmp.py`, `link_cmd.bat`, `relink.py`,
  `lst.bat`, `pecmp.py`, `run_k.ps1`, `docs.py`), the baselines (`game_build_exe_before.sha256`,
  `game_build_src_before.sha256`, `game_build2_src.sha256`, `applytest_src.sha256`, `boot_before.sha256`),
  `logs\` (patch logs, `configure1/2.txt`, `build1.txt`, `cmp_obj1.txt`, `classify1.txt`, `symcmp1.txt`,
  `pecmp_relink.txt`, `K0_run.txt`, `K1_run.txt`, `live\` K0 and K1 stderr, stdout, `_fps.txt`), `relink\A`, `relink\B`.

### 64.7 Not verified / Unconfirmed / Unofficial

- **Not verified**: the Hardware renderer and any GPU work from `game_build2` (no GPU run in this card); a live run;
  sound; targets other than `ps2EntryRunner` in tree 2 (replay tools, fuzzer, tests); that regenerating the EE C++
  from `ps2_recomp.exe` gives the copied files (they were copied, not regenerated); the stdout memory-card line past
  2,000 characters.
- **Unconfirmed**: how `ps2_pad.cpp` came to be older than its object (the diagnostic's own "remove" writes the file
  anew; something later restored an older time stamp; not traced).
- **Unofficial**: "tree 1" / "tree 2", the run tags K0 / K1, the `er418` script names.

## 65. ER-348: the HF raster skips the entries that cover no pixel (ER-324 follow-up 4; Worshipping Area's GPU bound) (Thu 10 - Fri 11 Dec 2026)

Written by ER-348 (Opus 5.5, high, Ultracode off), Thu 10 Dec 2026 12:31 Eastern (start, reading) and Fri 11 Dec 2026,
12:32 to 13:56 Eastern (the app was closed in between); LuciDin drove the live runs (12:33, 13:03, 13:07, 13:10).
Question (handoff ER-348, spike 63): Worshipping Area (the game's name) holds 40 FPS because the GPU needs 16.6 ms per
game frame there; about 12 is needed. Measure its GPU time by command kind, then cut the HF tile raster's per-pixel work
(register pressure, occupancy) with the same results bit for bit, behind a switch.

**Short answer: the raster's time was not arithmetic but entries that draw nothing; skipping them gives -21 % raster
on six captures, live -1.1 ms of GPU per frame and +2 FPS in Worshipping Area (40.3 -> 42.2), not 60.**
- **What the GPU does there** (run M1, command profile): 15.2 ms per frame with the profile on, of it the HF tile raster
  11.2 ms (74 %), copies into the pass buffer 2.3 ms (15 %), CLUT loads 0.9 ms. A capture of the standing view replays to
  its live end VRAM with the same profile (raster 10.8, GPU 15.6 ms), so the work below was done offline on it.
- **Not the arithmetic, not the registers**: diagnostic variants (not exact, timing only) without the fp64 Z
  interpolation, without the division's integer correction, or with Z's final step moved, run within 2 % of the
  shader; the texture sample is 1.9 ms (18 %) and the frame / Z read-modify-write 0.7 ms. Only removing every fp64 step
  takes the shader under the 128-register cap (80), and that variant changes the work, so it says nothing.
- **What it is**: a pass may stack 256 boxes on one 8 x 8 block (47 of the frame's 56 passes break on that budget), and
  the subgroup runs ER-281's per-entry body for every entry whose box meets its 16 x 2 pixels. Counted on the capture:
  **187,991 subgroup-entries walked, only 61,536 (33 %) with a pixel the triangle covers**; the other two thirds ran the
  record loads and gsk_triRow / gsk_triPixel only for gsk_triPixel to return at its coverage test. (ER-324's
  "pixel-primitive pairs drawn in HF" counts every in-box pixel: 2,125,250 here, of them 826,390 covered.)
- **The change (patch 48)**: `gs_tile_hf3.glsl` runs the body's own first operations (gsk_triRow, then gsk_triPixel up
  to the coverage test, with their range notes) per lane first, and the subgroup skips an entry no lane needs: raster
  10.75 -> 8.32 ms, GPU 15.6 -> 13.1 ms on the Worshipping Area capture, the same end VRAM.
- **Proofs**: replay matrix 184 Hardware replays, **184 of 184 equal to Software** (138 with the new raster at GS
  thread 0 / 1 / check, 46 with ER-324's), check mode 0 mismatches; fuzzer 61,000 steps, 0 differences; HF optest
  66.2 G cases, 0 mismatches; two planted errors caught; live check 0 mismatches.

The forty-eighth local patch `er348_gs_hf_cover.patch` works inside the Hardware renderer (the port's default since
ER-358): the new raster is the default; `PS2X_GS_HW_HFRASTER=ballot` keeps patch 37's (`gs_tile_hf2`), `old` patch 30's.

### 65.1 Worshipping Area's GPU time by command kind (run M1)

M1 (12:33, LuciDin drove; ER-414's counters exe, Hardware HF, `PS2X_GS_HW_CMDPROF_EVERY=2`, card 1 = his save (`boot\mc0`,
not imported over), card 2 = `p.ps2`, console hidden, muted, secondary monitor; F9 at 12:34:28; `work_er348\scripts\goplay.ps1
-Tag M1`). Standing view, 57-105 s (24 windows, 1,909 frames, 39.8 FPS), per game frame:

| Kind (command profile; a command's time includes its barrier wait) | Count | GPU ms | Share |
|---|---|---|---|
| HF tile raster, round-toward-zero / to-nearest | 51.3 / 4.0 | 10.84 / 0.39 | 71.3 % / 2.6 % |
| copy into the pass buffer | 55.3 | 2.31 | 15.2 % |
| CLUT loads (`gs_clut_par`) | 225.7 | 0.94 | 6.2 % |
| `gs_pass_aux`, readback copies, `gs_tile_defer`, uploads, scratch fills, the rest | - | 0.73 | 4.8 % |
| **total** | 514 commands, 55.3 passes, 43,656 draws | **15.21** | GS thread waits on the GPU 3.74 ms |

With the profile on the GPU reads 15.2 ms per frame (spike 63 without it: 16.6 ms; the two runs' views and timers
differ, Unconfirmed which accounts for it). The capture (`E:\Claude\Project Ringsmith\captures\gs\er348\
gs_20261211_123428_0`, one frame, 8,920 ops) replays to its live end VRAM (`e6c5b7b4...`) through Hardware: 56 passes
(47 budget breaks), 43,383 tile primitives, raster 10.81 ms, copies into the pass buffer 2.31 ms, GPU 15.60 ms.

### 65.2 Where the raster's time goes (the capture; interleaved rounds, minima)

Variants of `gs_tile_hf2.glsl` loaded late through `PS2X_GS_HW_SPVDIR` (`work_er348\scripts\variants.py`, `mkvar.py`,
`exp.sh`); the base variant compiles byte-identical to the built-in module. Registers from the driver
(`PS2X_GS_HW_PIPESTATS=1`).

| Variant (D = diagnostic, not exact) | Registers | Raster ms | End VRAM |
|---|---|---|---|
| ER-324's raster (patch 37) | 128 | 10.73-10.79 | live |
| D: Z's fp64 interpolation removed | 125 | 10.66 | differs |
| D: every per-pixel fp64 step removed | 80 | 15.40 (the wrong Z changes the work) | differs |
| D: the division's integer correction removed | 128 | 10.52 | live (never corrected here) |
| Z's final add and conversion moved right after its interpolation (exact) | 128 | 10.71 | live |
| D: no texture sample (a constant texel) | 128 | 8.89 | differs |
| D: point instead of bilinear | 128 | 9.45 | differs |
| D: no frame / Z read-modify-write | 128 | 10.06 | differs |
| D: counters (the per-entry atomics cost time) | - | - | live: 187,991 entries walked, 61,536 with a covered lane |
| **the coverage test first (patch 48)** | 128 | **8.32** | **live** |

### 65.3 The change (patch 48)

- **`gs_tile_hf3.glsl`** (new, with `gs_tile_hf3_rte.comp` / `_rtz.comp`): ER-324's raster; for each entry the ballot
  gives, a lane whose pixel is in the box, whose primitive the host cleared for HF and is a triangle first runs
  gsk_triRow and gsk_triPixel's operations up to the coverage test (the same functions on the same record words, with
  hf_reset and their notes). The lane runs the body if the pixel is covered or a result was out of range; otherwise it
  counts the pair as drawn (what the body did) and runs nothing. A sprite, a pixel the host's flag defers and a pixel
  out of the box behave as before. If no lane runs the entry (a ballot) the subgroup skips it: its key is 0 on every
  lane, so there is no atomicMax, as before.
- **Why it is exact**: for such a lane the body's state loads and per-pixel globals are set again before every use, and
  gsk_triPixel returns at the coverage test before reading or writing anything, so the body's only effects for an
  uncovered pixel were `++drawn` and, if a result of those first operations was out of range, the deferral; the test
  computes the same pure functions and keeps both. Every other entry runs the body unchanged for the same pixels in
  list order. The subgroup operations stay in uniform control flow.
- **Host** (`gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `CMakeLists.txt`): pipelines `gs_tile_hf3_rte` /
  `_rtz`; `PS2X_GS_HW_HFRASTER` unset = `gs_tile_hf3`, `ballot` = `gs_tile_hf2`, `old` = `gs_tile_hf`; the start-up line
  `[er324] HF tile raster: gs_tile_hf3 (ballot walk, coverage test first: ER-348), workgroups per tile 4/4`; the start-up
  self-test's pass path runs the raster chosen. The 20 earlier modules are byte-identical (their SHA-256 in the start-up
  lines before and after); the new modules equal the timed variant byte for byte. Registers 128, as before.

### 65.4 Proofs

| Check | Result |
|---|---|
| GS replay matrix, Software half (46 captures x GS thread 0 / 1 / check, 4 jobs; `matrix_sw.sh`) | 138 rows; 135 identical to ER-379's matrix, 3 new (one capture ER-379 did not have, this card's) |
| GS replay matrix, Hardware half (one replay at a time, the watchdog proven 13:13:28; `gpu_matrix.sh`) | **184 of 184 equal to Software** (end VRAM and frames digest): 138 with `gs_tile_hf3` at thread 0 / 1 / check, 46 with `ballot`; check mode 46 x 0 mismatches; exit code 1 on the same 11 captures and latch 1 on ER-270 beach 6, as in ER-379's matrix |
| Fuzzer (`er276_gs_fuzz --hw --xfer`, ER-324's shape at half the steps, seeds 3481-3489: `--clut --runs 40 --mx game`, `--clut --mx game`, `--runs 200`, `--clut --big --spread`, SF, `--stack 40`, `--stack 200 --mx game`, one with `PS2X_GS_HW_HFRASTER=ballot`, one with `PS2X_GS_HW_CLUT=serial`) | **61,000 steps, 0 differences** |
| HF optest (`er281_hf_optest --seed 3482`; its code unchanged) | **66,244,509,696 cases, 0 mismatches** |
| Planted P1: the coverage test one pixel to the right | the start-up self-test **refuses** (Hardware does not start); **caught** by all 6 captures (late); fuzz seed 3490 `--big --spread`: **caught**, step 59 |
| Planted P2: an out-of-range result in the test no longer runs the body | self-test passes; **caught** by the ER-141 corridor capture (late; the other 5 have no such pixel); fuzz seed 3490, 3,000 steps: **not caught** (as ER-324's N3: the fuzzer seldom makes an HF-cleared primitive whose coverage test leaves the range) |
| Live check L1 (13:03, `PS2X_GS_THREAD=check`, Hardware HF, the new raster; title, CONTINUE, Worshipping Area standing and walking, 200 s) | **10,549 presented frames, 13,200 VRAM + state compares, 2,651 returned values, 0 mismatches** (3 padding-only state differences, not counted, as before); picture normal |
| Headless check K1 (13:48, `game_build`'s exe with patch 48, no pad, 45 s) | Hardware HF with `gs_tile_hf3`, self-tests pass, 54 `[fps]` lines |
| Headless Software boots T1 / T2 (13:53, 45 s, no pad: `game_build`'s exe after the `ps2_pad` rebuild on `boot`; `game_build2`'s on `boot2`) | both boot; the stderr lines equal but for timings and one IOP printf ("sif hasn't been init") that T2 printed and T1 did not in its 45 s (not looked into; ER-418's 70 s boots matched) |

GPU safety: one GPU job at a time; every live run and the offline work under the watchdog, each proven on a planted
`DEVICE_LOST` line (12:32:55, 12:37:46, 13:02:59, 13:06:58, 13:10:01, 13:13:28, 13:48:13); 0 `nvlddmkm` events, 0
`DEVICE_LOST`. The offline watchdog of 12:37 also read the live runs' planted lines and exited at 13:02:59; no GPU job
ran without a watchdog. The matrix and fuzz ran unattended on LuciDin's yes (13:13-13:47).

### 65.5 Speed

**Replays** (the per-command profile, three interleaved rounds, minima; every replay ended with the same end VRAM):

| Capture | Raster ms, `ballot` -> new | GPU ms, `ballot` -> new |
|---|---|---|
| Worshipping Area (this card) | 10.71 -> 8.29 | 15.50 -> 13.05 |
| ER-270 beach 6 | 7.99 -> 5.59 | 10.64 -> 8.21 |
| ER-141 corridor | 5.61 -> 4.25 | 8.63 -> 7.26 |
| cutscene (ship) | 9.45 -> 7.34 | 12.44 -> 10.32 |
| beach (ER-276) | 9.24 -> 8.11 | 12.53 -> 11.60 |
| ER-280 cutscene 1 | 7.05 -> 6.17 | 10.54 -> 9.69 |
| **6 captures** | **50.05 -> 39.74 (-21 %)** | **70.28 -> 60.14 (-14 %)** |

**Live A / B** (LuciDin drove; the final exe, command profile every 2 s, card 1 save, the standing view of
Worshipping Area):

| Run | Raster | Stretch | FPS | GPU ms per frame | HF raster ms per frame | Draws per frame |
|---|---|---|---|---|---|---|
| A1 (13:07) | `ballot` (patch 37) | 51-59 s | 40.3 | 15.26 | 11.38 | 42,273 |
| B1 (13:10) | new (patch 48) | 116-150 s | 42.2 | 14.15 | 9.87 | 43,950 |

Live the raster gains 1.5 ms per frame and the GPU 1.1 ms (B1's view carried 4 % more draws and passes, so the like-for-like
gain is a little larger; Unconfirmed), against 2.4 ms on the capture. **Worshipping Area stays below 60**: the GPU needs
about 14 ms per frame with the profile on, still over the about 12 ms of spike 63, and the readback wait still decides
the 1 / 2-VBlank pattern. In A1 the game fell to about 25 FPS from 61 s (the presenter at 35-37, the GPU 40 % busy): not
looked into (outside the game, Unconfirmed); only its first standing stretch is used.

### 65.6 What is left

- The rest of the per-entry body: 61,536 useful subgroup-entries carry 13.4 covered lanes of 32 on average. Lanes could
  take different, pixel-disjoint entries at once (each pixel still in list order): up to about half the body runs
  again (Unconfirmed; divergent record loads and branches cost some of it).
- The copies into the pass buffer: 2.3 ms per frame, one per pass (ER-325's blob dedup).
- The pass budget: 47 budget breaks a frame (256 boxes on one 8 x 8 block); a dispatch ends with its slowest tile.
- The readback (ER-417), and the game thread (ER-254), once the GPU fits.

### 65.7 Files

- Recomp: `patches/er348_gs_hf_cover.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 48, this section.
- Patch 48's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_tile_hf3.glsl`, `gs_tile_hf3_rte.comp`,
  `gs_tile_hf3_rtz.comp`; changed `CMakeLists.txt`, `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`.
- Outside git, `C:\rs\recomp\work_er348\`: `a\` (the four files before, `a_md5.txt`), `scripts\` (goplay, run_play,
  load_play, watchdog, startdog, prof, stretch, rep, exp, minsum, stats, variants, mkvar, mkplants48, edit48, build,
  make_patch48, matrix_sw, gpu_matrix, cmp48, fuzz_campaign, chain), `var\` and `spv\` (the variants), `neg\` (the
  plants), `logs\` (`live\` M1, L1, A1, B1, K1; `rep\`, `gpu\`, the builds, the chain), `results\`, `fuzz_logs\`,
  `matrix_sw.txt`, `matrix_hw.txt`, `fuzz_campaign.txt`, `optest_full.txt`, `shots\`, `watchdog_*.txt`; capture
  `E:\Claude\Project Ringsmith\captures\gs\er348\`.
- `game_build`: patch 48 applied, `er142_gs_replay`, `ps2EntryRunner`, `er276_gs_fuzz` rebuilt at 12:47 (exe SHA-256
  `9ca2a75e...`; before: `a56826c3...`); then, on DISP-13's word (ER-418's finding, 64.4), `src/lib/ps2_pad.cpp` touched and
  the three rebuilt at 13:52: the build log names `ps2_pad.cpp.obj`, ER-335's `PS2X_ER335_AUTOSTART` string is gone from
  the exe; final exe SHA-256 `0557ecce...`.
- `game_build2` (ER-418 follow-up 2: the two-tree rule's first patch, and it worked): its four files equal the files
  before (`work_er348\a`), patch 48 applied with `patch -p1 --binary`, the seven files' SHA-256 equal in both trees,
  `tools\recomp\build_game2.bat ps2EntryRunner er142_gs_replay er276_gs_fuzz` (13:52; the log names the two new shaders,
  `er277_vk.cpp.obj` and `gs_gpu_backend.cpp.obj`), exe SHA-256 `90fa1ac9...` (before `7bc5b7fd...`); headless Software
  boot T2 (65.4). No GPU run in tree 2.

### 65.8 Not verified / Unconfirmed / Unofficial

- **Not verified**: Worshipping Area at 60 (it is not); `game_build2` in Hardware (no GPU run there); the beach after the opening and the opening's first view live
  (the replays suggest -1 to -2.4 ms of GPU on beaches and cutscenes); the GPU time without the command profile; places
  other than these.
- **Unconfirmed**: why A1 slowed from 61 s; the like-for-like live gain; that lane packing would help (65.6); which of
  the profile or the view accounts for 15.2 against spike 63's 16.6 ms.
- **Unofficial**: `PS2X_GS_HW_HFRASTER=ballot`, "coverage test first", `gs_tile_hf3`, the variant and plant names, the
  run tags M1 / L1 / A1 / B1 / K1 / T1 / T2.

## 66. ER-420: the HF raster, part 2: each lane on its own pixel's entries, and an exact corner cull (ER-348 follow-up) (Sat 12 Dec 2026)

Written by ER-420 (Opus 5.5, high, Ultracode off), Sat 12 Dec 2026, 13:52 to 15:10
Eastern (offline part). Question (spike 65.6): after
patch 48 the subgroup-entries that draw carry 13.4 covered lanes of 32; let the lanes work on different, pixel-disjoint
entries at once, bit-exact, after estimating the saving.

**Short answer: it pays, and the larger gain was somewhere else.** Lane packing halves the body runs (61,536 -> 33,231 on
the Worshipping Area capture) and takes the raster from 8.35 to 6.30 ms. With the bodies packed, most of what was left was
the coverage walk: one entry after another, each waiting for its own record loads. Fetching a window's 32 entries at once
and dropping the entries that cannot cover a pixel by an exact corner test takes the raster to 3.20 ms. Six captures: raster
40.5 -> 16.2 ms (-60 %), GPU 61.4 -> 37.1 ms (-40 %), the same end VRAM. **Live (12 Dec, 17:24): GPU per frame
in Worshipping Area 13.7 -> 8.1 ms and in the opening's first view 11.7 -> 7.8 ms, the first view at 60.0 FPS. Worshipping Area
still showed 40 FPS, now limited by the game thread, under foreign load that also spoiled the beach: not counted.**

### 66.1 The estimate (counters on ER-348's capture, late-loaded shaders, the same end VRAM)

| Body runs (subgroup iterations) per frame | Count |
|---|---|
| patch 48: one entry at a time | 61,536 |
| each lane its own entries, window of 32 list entries | 33,231 |
| window of 128 / 256 / the whole list | 30,346 / 29,730 / 29,439 |
| floor: covered pairs / 32 | 25,825 |

The window of 32 (one bit per entry in a word, one entry per lane) takes most of it, so it was kept.

### 66.2 The steps (the same capture; interleaved rounds, minima; D = diagnostic, wrong pixels)

| Variant | Raster ms | GPU ms |
|---|---|---|
| patch 48 (`gs_tile_hf3`) | 8.35 | 13.15 |
| v1: bodies per lane | 6.30-6.32 | 11.08-11.10 |
| D: v1 without the bodies (the coverage walk alone) | 4.74-4.76 | 9.50 |
| D: the box loads and the ballot only / no list at all | 0.63 / 0.32 | 5.37 / 5.08 |
| v2: the coverage tests per lane too (loads diverge) | 7.08 | 11.84 |
| v3: the window's operands fetched by 32 lanes at once, then shuffled | 4.59 | 9.35 |
| **v4: v3 with the corner cull (patch 49)** | **3.20** | **7.99** |

A dispatch has about 17 tiles here, so few subgroups run at once and each one's chain of loads sets the time (a reading
from these rows, Unconfirmed by a GPU profiler). 187,991 subgroup-entries meet the rectangle; 77,799 are left after the
cull (61,536 cover a pixel). Registers 128, as before.

### 66.3 The change (patch 49)

- **`gs_tile_hf4.glsl`** (new, with `gs_tile_hf4_rte.comp` / `_rtz.comp`). Per window of 32 list entries: (1) each lane
  fetches one entry's box and coverage operands; (2) the same lane tests that triangle at the corners of its box within the
  subgroup's rectangle; (3) the entries left get patch 48's coverage test per pixel, operands by shuffle, and each lane
  keeps a bit mask of the entries its pixel runs; (4) each lane runs ER-281's body for its own entries, lowest bit first.
- **Why it is exact** (the shader's header has the full argument): a pixel stays with one lane, which runs its entries in
  list order. The computed barycentrics are monotone in x and y because rounding keeps order, so the corners bound every
  pixel; the cull is used only where the operands' range proves that no pixel could leave the hardware-float range. The
  last-read key is stored for the subgroup's last reading primitive only, the one `gs_pass_aux.comp` looks at.
- **Host**: pipelines `gs_tile_hf4_rte` / `_rtz`; `PS2X_GS_HW_HFRASTER` unset = `gs_tile_hf4`, `cover` = `gs_tile_hf3`,
  `ballot` = `gs_tile_hf2`, `old` = `gs_tile_hf`. The 22 earlier modules keep their SHA-256.

### 66.4 Proofs (12 Dec, 14:03-14:56)

| Check | Result |
|---|---|
| Replay matrix, Software (46 captures x GS thread 0 / 1 / check) | 138 rows, all as ER-348's |
| Replay matrix, Hardware | **184 of 184 equal to Software**: 138 `gs_tile_hf4`, 46 `cover` |
| Fuzzer campaign (seeds 4201-4204, 4206-4210) | 79,000 steps, 0 differences (71,000 `gs_tile_hf4`, 8,000 `cover`) |
| HF optest (seed 4202) | 66,244,509,696 cases, 0 mismatches |
| Corner cull against the per-pixel test (variant CK: culled entries walked too), 46 captures | 0 entries wrongly dropped; with P1 planted the check fires on 6 of 6 |
| Control: the real shader on the plants' seeds (4290, 4291, 4302, 4303) | 27,000 steps, 0 differences |

| Planted error | Captures (6) | Fuzzer | Start-up self-test |
|---|---|---|---|
| P1 the cull uses the wrong corner | caught, 6 of 6 | caught (4290, 4291) | refuses |
| P2 a lane runs its entries last first | caught, 6 of 6 | caught by 4291 (`--stack 40`), not by 4290 | refuses |
| P3 the last-read key of the first primitive | not caught | caught by 4302 (`--runs 200`) and 4303 (`--stack 40`); not by 4290, 4291, 4301 | passes |
| P4 a deferral does not end the lane's list | not caught (no deferred pixel in any capture) | caught by 4291, not by 4290 | passes |

GPU safety: one GPU job at a time under the watchdog (proven 13:54:35); 0 `nvlddmkm` events, 0 `DEVICE_LOST`.

### 66.5 Speed

| Capture (raster / GPU ms; three interleaved rounds, minima; same end VRAM) | patch 48 | patch 49 |
|---|---|---|
| Worshipping Area (ER-348) | 8.37 / 13.52 | 3.20 / 8.07 |
| ER-270 beach 6 | 5.97 / 8.60 | 1.05 / 3.68 |
| ER-141 corridor | 4.31 / 7.62 | 2.06 / 5.08 |
| cutscene (ship) | 7.45 / 10.42 | 2.66 / 5.65 |
| beach (ER-276) | 8.18 / 11.51 | 4.01 / 7.84 |
| ER-280 cutscene 1 | 6.22 / 9.72 | 3.27 / 6.75 |

**Live run L2** (12 Dec, 17:24:24 to about 17:30; LuciDin drove; START line in `live_gate_log.txt`; the counters exe with
patches 1-49, Hardware HF, card 1 = LuciDin's save, not imported over, unchanged by hash; muted, secondary monitor). In the first
140 s patch 48's raster (`hf3`) and patch 49's (`hf4`) alternated every 5 s in the same view; the first half second after each
change is left out. GPU ms are the GPU's own timestamps.

| Counted | Raster | FPS | Late frames | GPU ms per frame | Game CPU ms | Readback GPU wait, median / p90 |
|---|---|---|---|---|---|---|
| Worshipping Area, 55-94 s (GPU and waits only) | hf3 | see below | see below | **13.71** | 15.25 | 0.50 / 2.81 |
| same | hf4 | see below | see below | **8.14** | 15.50 | 0.49 / 0.93 |
| the opening's first view, 125-135 s (other programs 7-13 % of the CPU) | hf3 | 56.2 | 6.7 % | **11.74** | 10.80 | 0.61 / 4.38 |
| same | hf4 | **60.0** | **0.0 %** | **7.83** | 10.88 | 0.31 / 0.42 |

The first view's pieces are short (4.5 and 4.0 s); the 20 s of the opening that follow (141-161 s, hf4, other programs 7-28 %)
ran at 59.8 FPS with 0.3 % late frames. ER-414 on 9 Dec: 57.0 FPS, 5.1 % late, GPU 13.3 ms in the same view.

**Seen under foreign load, not counted** (CPU used by other programs from the load log; ER-414's run had 4-7 %):

| Stretch | Other programs | FPS | Late frames | GPU ms | Game CPU ms |
|---|---|---|---|---|---|
| Worshipping Area, hf3 / hf4 | 12-20 %, 38 % at 80-90 s | 37.9 / 40.0 | 57.9 / 49.7 % | 13.71 / 8.14 | 15.25 / 15.50 |
| the opening, 224-247 s, hf4 | up to 96 % | 30.0 | 99.9 % | 6.26 | 18.97 |
| the beach after the opening, 311-333 s, hf4 | 52-70 % | 30.8 | 94.5 % | 7.85 | 20.85 |

The log names no programs. Several builds, scripts and games of another project ran right after the run, some started during
it: the likely cause (Unconfirmed). The game thread's CPU rises with the load (the beach 12.0 ms on 9 Dec, 20.9 here).

- **Worshipping Area is no longer bound by the GPU**: the readback wait is under 1 ms at p90. What fills its frame is the game
  thread, 15.5 ms here and 13.9 ms on the quieter PC of 9 Dec; whether it holds 60 on a quiet PC is open.
  LuciDin saw "minimal slowdown" there in ER-429's live run the same day (16:17; tree 3's exe with keyboard and mouse,
  `gs_tile_hf4`), and its `[fps]` log agrees: the same bridge view, 137-190 s, 53.2 FPS on average (about 40 before patch 49),
  59.3 over 160-170 s with 14.0 ms of game CPU per frame; it dipped (42-48, once 30 for 4 s) in the seconds when the game CPU
  rose to 15-23 ms. No load log in that run, so what caused the dips is not known.
- **ER-421**: the opening's first view holds 60 without a readback change (ER-417). The beach needs a run on a quiet PC; its
  readback wait was 0.36 / 0.53 ms, so the readback is unlikely to be what it lacks (Unconfirmed).

**L1** (15:02-15:06) was started before LuciDin was ready and nobody drove it: logos, movie, title and demo loop for 228 s,
without a fault; its numbers are not used.

L1's watchdog proof stopped every process named `ps2EntryRunner`, as the copies of earlier cards do, and so probably ended a
run of ER-384 (discarded and repeated there). This card's copy now stops only its own game PID and tree 1's offline tools, and
`goplay.ps1` does not launch while another game runs.

### 66.6 What is left on the capture (patch 49, GPU 8.3 ms with the profile)

Raster 3.17, copies into the pass buffer 2.68, CLUT loads 0.95, readback copies 0.59, copy into local memory 0.35 ms. The
next GPU lever there is the copies (ER-325), then the pass budget (ER-422). Not started.

### 66.7 Not verified / Unconfirmed / Unofficial

- **Not verified**: FPS in Worshipping Area and on the beach on a quiet PC; the live check mode. The deferral path is proven by the fuzzer only.
- The host's check of the device's subgroup operations came after this card: patch 52 (section 69).
- **Unofficial**: `PS2X_GS_HW_HFRASTER=cover`, "corner cull", `gs_tile_hf4`, the variant and plant names.

### 66.8 Files

- Recomp: `patches/er420_gs_hf_lanes.patch` (+ `C:\rs\recomp\patches\`), `patches/README.md` row 49, `README.md` (the
  raster's switch), this section.
- The patch file's SHA-1 is `729578e8...`. DISP-14 approved it as `5feb9a13...`; the file was written again before the commit,
  which changed the timestamps in its header lines only (both give the same seven files, byte for byte).
- Patch 49's files (in `game_build\ps2xRuntime`): new `shaders/gs/gs_tile_hf4.glsl`, `gs_tile_hf4_rte.comp`,
  `gs_tile_hf4_rtz.comp`; changed `CMakeLists.txt`, `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`.
- `game_build`: patch 49 applied, `ps2EntryRunner`, `er142_gs_replay`, `er276_gs_fuzz`, `er281_hf_optest` rebuilt (exe SHA-256
  `cdd334c8...`; before `0557ecce...`). `game_build2`: not touched by this card (ER-384 applies it there).
- Outside git, `C:\rs\recomp\work_er420\`: `a\` (the four files before), `hf4\` (v1-v4 and the final shader), `scripts\`,
  `var\`, `spv\`, `neg\` (plants, the cull check), `results\`, `logs\`, `fuzz_logs\`, `matrix_sw.txt`, `matrix_hw.txt`,
  `fuzz_campaign.txt`, `optest_full.txt`, `ctr\` (the counters exe for the live run; never shipped).

## 67. ER-384: sound S1, movie sound and the IOP memory fix (sound_design.md) (Sat 12 Dec 2026)

Written by ER-384 (Opus 5.5, high, Ultracode off), Sat 12 Dec 2026, 13:53 to 17:56 Eastern. Question (`sound_design.md` section 7,
card S1): free and reuse IOP memory (B4), give the port a minimal sound chip with real PCM timing, and let the movies use
the shipped remote-sound code.

**Short answer: movies have sound, and it is the disc's, sample for sample.** With `PS2X_AUDIO=1` the opening movie and the
attract loop's demo movie play their PCM track times the volumes the game sets; a recording of the demo movie (2,769,920 stereo
samples) equals that with no difference. Nothing changes for muted runs except the memory fix.
- **B4 was worse than predicted.** Not only music banks failed: after the first movie the game's own system bank (694 KB)
  no longer fitted either, and by the fourth cycle the movies' sound buffer failed too. Now the heap returns to the same state
  after every movie, and a music bank loads in the game (67.1).
- **A third fault had to be fixed, in the movie demuxer.** The HLE threw away audio packets the game had no room for; with
  sound played at its real rate that turned the track into noise after 1.5 s (67.4).
- **The Agetec logo movie is silent on the disc**: its whole PCM track is zeros. There is nothing to hear there.

### 67.1 B4: IOP memory is freed and reused

- `sceSifFreeIopHeap@0x001D3378` is bound (`make_configs.py`, `EXTRA_STUBS`): the analyzer had bound init and alloc only, and
  the shipped free returned at once because the bound init never sets its "ready" flag.
- `IopMemory::allocate` takes the lowest block that fits (it only moved forward); `QueryMaxFreeMemSize` and
  `QueryTotalFreeMemSize` answer from the real block list.
- `PS2X_IOP_FREE=0` runs the original of both. `PS2X_IOP_HEAP_LOG=1` prints every request.

| Request (headless, Software) | `PS2X_IOP_FREE=0` | fixed |
|---|---|---|
| System bank at boot, 0xAD7F0 bytes | fits | fits, freed after its upload |
| System bank again, after the first movie | **fails** (0xC610 left) | fits, the same address |
| Movie buffer, 0x6000, fourth movie | **fails** | fits |
| CONTINUE to Cliff Forest: effect bank 0x35DF0 | never asked for: its header (0xBD0) fails | fits |
| CONTINUE to Cliff Forest: **music bank 0xB3B60** and its sequence | **fails**: its header fails | **fits**; MODMIDI then checks the sequence's chunks |

The design's fear that a scripted music change waits for ever was not tested: no such script was run.

### 67.2 The chip (new `ps2xIOP/src/emulator/core/iop_spu2.h` / `.cpp`)

| Part | What |
|---|---|
| Registers | 16 bits wide, 0x1F900000-0x1F900FFF, and the two DMA channels (0x1F8010C0, 0x1F801500) |
| Clock | one sample per 768 IOP cycles. Every register access, DMA access and event brings the chip up to date first, so results do not depend on when the host looks |
| PCM input ("AutoDMA") | per core a buffer of two 256-sample halves, read round and round; when the mixer enters one half the other is filled by DMA (1,024 bytes: 256 left, then 256 right). MADR moves with it: that is the play position the game reads |
| End of a transfer | interrupt 0x24 / 0x28; LIBSD's own handler starts the other half of the ring |
| Reset and status | status clears when the core is off or no transfer is selected, so LIBSD's reset no longer times out (no `SPU:T/O`) |
| Mixer | input volume, mixer gates, core 0's main volume, through core 1's external input, core 1's main volume; 16-bit clamps |
| Ordinary sound DMA | timed as before, data dropped (S3) |
| Out | `IopHost::audioSamples`; the host keeps about 60 ms in a lock-free ring read by raylib's audio callback, which runs up to 0.5% fast or slow to stay there |

**The IOP clock had to be corrected for this.** An RPC or a module start runs its instructions at once, outside the IOP's time
slices, and each used to push the IOP clock ahead of the console's for good. With the chip on that time is taken out of the
next slices. The sound card confirms the rate: through the 62 s opening movie the ring stayed between 47 and 58 ms with no stretching.

### 67.3 `sceSdRemote` as shipped

`sceSdRemoteInit` / `sceSdTransToIOP` / `sceSdRemote` (0x001E2788, 0x001E2850, 0x001E28D0) are recompiled (`DROP_STUBS`), so the
player's commands reach the disc's SDRDRV and LIBSD. Without the chip they get the HLE versions back at start-up (a game
override in `Stubs/Audio.cpp`), because the real ones need a chip that answers.

**Regenerated code:** the old config reproduces tree 2's generated files byte for byte; the new one changes
`func_001D3378`, `func_001E2788`, `func_001E2850`, `func_001E28D0`, `register_functions.cpp` and `ps2_recompiled_stubs.h`, nothing else.
Every tree needs these six files with the patch. They are game-derived and outside git, in `C:\rs\recomp\work_er384\out_new\`: the
four functions and `register_functions.cpp` go into `ps2xRuntime\src\runner`, `ps2_recompiled_stubs.h` into `ps2xRuntime\include`.
Tree 2 has them; ER-420 and ER-429 put them into trees 1 and 3.

### 67.4 The demuxer dropped packets

The player copies an audio packet only if its 48 KB ring has room, and returns 0 if not. The shipped libmpeg
(`func_001DAD18`, C in our decomp) then stops and returns the bytes up to the last accepted packet, so the game offers the rest
again. The HLE took everything and ignored the answer. While the play position was invented nobody could notice. Now the HLE
keeps refused packets and reports what the shipped code reports. On with the chip only (`PS2X_MPEG_CB_RESULT` decides by hand):
with the invented position the movies would starve.

### 67.5 Proofs

Tree 2, Software renderer, hands off, console hidden. The first three rows ran on patches 1-48 plus this card; patch 49 (the GPU
raster, no file in common) came in afterwards, and the rows below them ran with it.

| Proof | Result |
|---|---|
| Recording against the disc (F_on, 10 minutes; `proof_movie.py` takes the PCM out of the `.PSS`, applies the logged volumes and compares) | `ERDEMO.PSS` three times in full: **2,769,920 stereo samples each, 0 differ**. `EROPEN.PSS` three times in full: equal up to 62.58-62.59 s, then 1,750 to 1,877 samples of the ring repeating (67.7); a fourth, cut off by the end of the run: 834,624, 0 differ. `AGETEC.PSS` seven times: silent on the disc, silent here. Outside movies: no sample other than 0 |
| ER-335's hands-off test (the same run) | 13 movies ended in 10 minutes; every ring given back; **no PCM block late**; no `SPU:T/O` |
| ER-335's skip test (Start at 17 to 73 s, ten runs) | 10 of 10: the movie and its sound stop, the title follows |
| Sound card open, volume 0 (90 s) | 0 gaps; ring 47-58 ms while the movie plays |
| Known-answer tests (`ps2_iop_spu2_tests`) | 6 of 6: heap reuse, registers and reset, DMA timing, the paced PCM ring on each core against computed samples, an interrupt found by a register read. With `PS2X_IOP_FREE=0` the heap test fails, as it must. Upstream's four IOP test programs pass with the chip off and on |
| Muted run, chip off | 5 minutes on the patch-49 build: seven movies, seven rings taken and given back; the sound model is the original (its `SPU:T/O` lines are there too) |
| NEWGAME's story movie (`TEXT0.PSS`) | 114 s, 5,470,464 stereo samples, **0 differ**; the game goes on into the boat scene |
| Frame cost | Standing in Cliff Forest (game-thread CPU per VBlank, medians of 28 s, two pairs in turn): off 2.754 and 3.103 ms, on 2.758 and 3.063 ms. No measurable cost; the runs differ among themselves by 0.35 ms. The chip alone: 1.1 ms per second of sound while a movie plays (0.02 ms per frame), 0.1 ms otherwise. Movies: not comparable, the player spins on the game thread in both |
| LuciDin's ears (L1, 17:37, build tree 2 with patches 1-50, 52 and 56, Software, the opening movie) | **"Sound right and in sync"**. No gap at the sound card; the run's recording equals the disc as above |

### 67.6 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_AUDIO` | unset or `0` | muted, and the original sound model (no chip): as before |
| | `1` | the chip, the shipped `sceSdRemote`, and the sound card |
| `PS2X_SPU2` | `1` / `0` | the chip on without a sound card / off whatever else is set |
| `PS2X_AUDIO_WAV` | a file | records the chip's exact output (turns the chip on) |
| `PS2X_AUDIO_BUFFER_MS`, `PS2X_AUDIO_VOLUME` | 60; percent | the ring's size; the volume of what is heard, not of the recording |
| `PS2X_IOP_FREE` | `0` | B4's original behaviour |
| `PS2X_MPEG_CB_RESULT` | `0` / `1` | 67.4 off / on |
| `PS2X_SPU2_LOG`, `PS2X_SPU2_PROF`, `PS2X_IOP_HEAP_LOG` | `1` | logs |

### 67.7 Not verified / Unconfirmed / Unofficial

- **No comparison with a console or PCSX2.** The proof is against the disc's data and our own arithmetic.
- **Unconfirmed:** rounding down after each volume (each 0x7FFF step costs one unit on half the samples); the 256 to 512 samples
  (up to 11 ms) before the first block is heard; that the input falls silent when it is switched off (the game mutes first);
  the meaning of status bit 7; core 0's main volume coming before core 1's input.
- **The last 44 ms of the opening movie repeat the ring** (peak 99 of 32,768): the player refills its buffer only while it
  asks for pictures, and mutes a little after the last one. The console's player is the same code, but its exact tail is unknown.
- **After a Start skip** the ring repeats for about 50 ms before the mute, there at the music's own level (measured in one skip). The
  same shipped code as above; whether the console does it as long is unknown.
- Main volume sweeps are asked for when the driver closes (0xFFFF, then 0): not modelled, reported once (S5).
- Not run: the Hardware renderer; the ending's movie (`STAFF.PSS`); NEWGAME's second story movie (`TEXT1.PSS`); voice lines.
- **Unofficial:** "held" packets, the switch names, the run tags.

### 67.8 Files

- Patch 50 is made on top of patch 49. Applied to copies of tree 1's files (patches 1-49) it gives tree 2's 19 files byte for byte.

- Recomp: `patches/er384_sound_s1.patch` and its README row (50), `tools/recomp/make_configs.py`, `README.md` (sound settings), this section.
- Outside git, `C:\rs\recomp\work_er384\`: `base\` (the files before), `out_old\`, `out_new\` (generated code), `scripts\` (the edits; `er384_run.ps1`;
  `proof_movie.py`, `movies.py`, `cost.py`; the temporary key presser `er384_keys.py`, not in the patch), `iop_tests\`, `logs\`,
  `notes\for_S3_ER386.md`; recordings (disc audio) in `E:\Claude\Project Ringsmith\captures\audio\`.

### 67.9 Follow-up: a stall of the PC repeated the movie's sound (patch 56, the same day)

Found in the check after patch 52: twice in one run the game thread stood still for about 100 ms, and each time the opening's
sound ring played once more (128 ms heard twice). What stalled that run is not known (other cards' load, or the recording's own
writes to a USB hard disk).

- **Cause.** After a stall the runtime catches up by up to 250 ms in one go. That moves the IOP and the chip, but the game cannot
  refill its 128 ms ring until it is over. The console's two processors run side by side and never do this.
- **Change** (`EeScheduler.cpp`): with the chip on, the catch-up is at most 50 ms; the rest of the stall becomes a pause of the
  whole console. Without the chip it stays 250 ms. `PS2X_EE_CATCHUP_MS` (1 to 250) decides by hand.

| Forced stalls during the opening (temporary diagnostic) | 250 ms | 50 ms |
|---|---|---|
| 120 ms, every 7 s | the ring repeats at every stall (9 of 9) | **never** |
| 400 ms, every 7 s | not run | 1 of 9 |
| 200 ms, every 2 s | the ring repeats at every stall (with the picture change in; more than 50 times in 63 s) | about every fourth stall |
| VBlanks per second, Cliff Forest, 30-49 FPS in Software | 59.97 | 59.93 |
| the same, NEWGAME's boat scene, 17-19 FPS in Software | 59.93 | **59.45** |

- **Open (S6): each stall leaves the picture one frame (33 ms) behind the sound until the movie ends.** The sound keeps its place. Six
  stalls of 100 ms made the opening 0.2 s longer, and 250 ms ones no more than that. After about ten the stored sound runs out and the
  ring repeats once, then at about every fourth stall.
- **Where the frame is lost:** not in the handing over. Three ways were measured with the player's own queue and its counter of missed
  pictures: the HLE's schedule as it is, late pictures catching up, and no schedule at all (as the shipped library). In all three the
  queue holds 4 of 5 pictures before and after every stall and the counter stays at 0. So the player's display step
  (`func_001C6E30`, run at each VBlank) loses the time itself, probably because the caught-up VBlanks arrive in one burst
  (**Unconfirmed**). None of the changes was kept, nor a limit of 33 ms, which did not help either.
- **It happens without planted stalls on a busy PC.** In the closing check (final4, 17:57, other cards at work) four seconds of the
  opening lost about 12 pictures between them (0.4 s) and the ring repeated once, at 46.4 s. The listening run and the two checks before
  it lost none. Not tried, for S6: letting the game run between the caught-up VBlanks, or a limit of one VBlank (17 ms).
- **The price:** in a scene below about 20 FPS the game's clock runs 0.8% slow with the chip on. For S6, with the output buffer.
- **What is heard** (two planted stalls in the opening, sound card at volume 0): 50 ms, nothing; 100 ms, one gap of 51 and 57 ms;
  250 ms, one gap of 200 and 209 ms. The sound then goes on where it stopped. With the old limit the gaps are 40 to 191 ms, and
  128 or 256 ms are heard twice as well.

## 68. ER-429: keyboard and mouse with free-look, and a third build tree (Sat 12 Dec 2026)

Written by ER-429 (Opus 5.5, high, Ultracode off), Sat 12 Dec 2026, 15:06 to about 16:50 Eastern. Specification:
`docs/input_design.md` (ER-419), its card K1. Patch 51, `patches/er429_keyboard_mouse.patch`.

**Short answer: the port plays with keyboard and mouse.** Attack, magic, the five rings on 1 to 5 and the wheel, E to
interact, Shift to walk slowly, the menus, and free-look as an option (off by default). LuciDin played it on Sat 12 Dec
("Done, looks good"). `PS2X_KBM=old` is the mapping from before, `PS2X_KBM=off` leaves the keyboard, the mouse and
the function table alone. How to use it: `docs/controls.md`.

### 68.1 How it is built

| Part | File (in the tree's `ps2xRuntime`) | What it does |
|---|---|---|
| Logic | `kbm_map.h` / `.cpp` | time-stamped events in, DualShock 2 buttons out, once per pad read; two contexts; the layout as a table (ready for ER-430's file). No Windows, no game memory |
| Host | `ps2_host_kbm.h` / `.cpp` | raw input (`WM_INPUT`) on its own thread; focus; holds and frees the pointer; the settings `PS2X_KBM` |
| In the step | `er_free_look.h` / `.cpp` | our functions in front of `func_00119FE0` and `func_00126338`: mouse turning, rings, the two meanings of Cross; the record (`PS2X_KBM_RECORD`) |
| Start | `er_free_look_install.cpp` | reads the settings, puts the two functions into the table, starts the reader; logs `[kbm]` lines |
| Changed | `ps2_pad.cpp`, `ps2_runtime.cpp`, `ps2_debug_panel.cpp`, `CMakeLists.txt` | the pad read asks the new code; `SetExitKey(KEY_NULL)`; the pointer once per drawn frame; the F1 panel frees the pointer |

No generated file changes. One step: pad read (context and buttons), later `func_00119FE0` (rings, then the view, then
Cross = "Shift or a pad's Cross"), later `func_00126338` (Cross = "E, Space or a pad's Cross").

### 68.2 Where it differs from the design

- **Held movement keys go on when walking starts again** (after a conversation or a menu). The design released every
  held key; W would then have died after every message. Only the eight movement actions and Shift do this, as a held
  d-pad does on the console; a held click, E or Esc still counts as released.
- **The input pause (0x1FF4FC) counts as over at 1**, not at 0: `func_00119FE0` counts it down before it tests it, and
  our function runs before that.
- **Any key is ignored while Alt or a Windows key is held**, not only Enter: Alt+Tab would otherwise have opened the menu.
- **Middle click gives both look buttons for one step**, however long it is held (held on a pad they also push the view
  while the game levels it).
- **At most 16 wheel notches wait in a menu**; scrolling back takes back what is still waiting.
- The test on the ring slot is the game's own (the ring's record starts with 0xFF), not "id is 0".

### 68.3 Proof

| Check | Result |
|---|---|
| Offline tests (`tools/recomp/er429_kbm_tests.cpp`, the same sources as the tree) at 60, 30 and 20 steps a second | 6,574 checks, 0 failed: every key in both contexts and all four Controller Configurations; short, double and held presses; wheel; focus loss; every guard; yaw wrap, pitch limit; next / previous / direct ring for all 32 ways to fill the slots and all 5 selections, "next" against the decomp's own code; the two meanings of Cross |
| The tests can fail | 23 deliberate breaks of the sources, 23 noticed |
| Once per step | in the game, 3,580 steps compared in two scripted runs: one run of our function per pad read |
| Scripted runs in the game (Software, tree 3, a temporary event player, not in the patch) | loads a save by itself; the view turns right and up as the hand does; 4,500 counts = half a turn; stops at +-1.0 up and down; levels; Shift walks at half speed; keys 1 to 5 and the wheel select the five rings (the ring window shows them) and the charge restarts; magic costs MP, the sword swings; Esc opens and closes the menu; E opens the save stone; mouse movement made in the menu is dropped |
| `PS2X_KBM=off` | both table slots hold the game's own functions (logged as places in the exe, the same as those our functions call with `on`); 70 s of boot: the log equals the base exe's (patches 1-49) but for our one line, frame times and one "sif" line of the IOP that comes and goes in older runs too |
| Live run L1 (LuciDin, Hardware, 16:17 to 16:23, 5.6 minutes, free-look on, sensitivity 1) | Worshipping Area and caves: 43 sword clicks, 13 magic, 79 ring changes over all five slots, 26 changes between walking and menus, the window left 6 times with every key released; 59 steps a second (median), slowest 1 % 30; no GPU fault |
| The recording of L1 replayed offline | 19,280 pad reads and 13,022 walking steps, 0 differences |

The recording is the next offline test: `E:\Claude\Project Ringsmith\captures\kbm\er429_L1_kbm.txt` (SHA-256
`36e4ccc11d49...`); `er429_kbm_tests.exe <file>` replays it.

Confirmed for the design's open points: plus pitch is up; the masks are as its table says; our function runs once per
step; a text can show while the player can walk (the name of a gem picked up).

### 68.4 Tree 3

`C:\rs\recomp\game_build3` with `C:\rs\recomp\boot3`, made by section 64.2's steps (script `tree3_make.py`): clone at
e563698, patches 1-49 (all applied), the 3,616 generated files and `register_functions.cpp` copied from `game_build`,
CMake cache equal to `game_build`'s once the path is set aside, FFmpeg copied instead of downloaded, build 314 steps,
`-j 4`. `boot` was only read (72 files unchanged, copies equal). Patches 50 and 52 and the six regenerated files went
in after the live run: at that point all 3,989 source files were byte-identical to `game_build`'s; patch 56 followed (16:40). Build script:
`tools/recomp/build_game3.bat`.

### 68.5 Files

- Recomp: this section, `patches/er429_keyboard_mouse.patch` and its row, `README.md`, `docs/controls.md`,
  `docs/input_design.md` section 9, `tools/recomp/er429_kbm_tests.cpp`, `build_er429_tests.bat`, `build_game3.bat`.
- Outside git: tree 3 and `boot3`; `C:\rs\recomp\work_er429` (sources, scripts, logs, screenshots, `diag_play.py` = the
  temporary event player, `mutants.py`, `er429_run.ps1` = one run with slot file, watchdog and live gate).

### 68.6 Not verified / Unconfirmed / Unofficial

- **Not verified**: a pad and the keyboard used together in a live run; free-look turned off in a live run; a
  high-resolution or left-handed mouse, remote desktop mice, keyboards other than LuciDin's; the F1 panel with
  free-look on; more than one mouse; holding Left Shift for long (Windows' Sticky Keys question after five presses is
  not suppressed); patches 50, 52 and 56 together with 51 in a live run (50 and 52: 70 s boots; 56: only built).
- **Unconfirmed**: the default sensitivity (0.04 degrees per count): LuciDin found nothing wrong with it in one run.
- **Unofficial**: every name in the new files; the run tags.

## 69. ER-437: the Hardware renderer checks the device's subgroup operations (ER-420 follow-up) (Sat 12 Dec 2026)

Written by ER-437 (Opus 5.5, high, Ultracode off; in ER-420's session), Sat 12 Dec 2026, 15:13 to 15:45 Eastern. Question
(DISP-14, reading patch 49): the tile rasters use subgroup arithmetic, ballot and shuffle, but nothing asks the graphics card
whether it has them; another player's card may not.

**Short answer: it asks now, and steps down.** Without ballot or shuffle the renderer uses ER-281's raster (`gs_tile_hf`),
the same picture, slower; without basic or arithmetic, which every tile raster needs, the game uses Software. This
machine's card has all of them, so its raster does not change. Each case was forced here: 322 replays equal to Software.

### 69.1 What each shader needs (read from its SPIR-V)

| Shaders | Subgroup operations |
|---|---|
| `gs_tile` (soft float), `gs_tile_hf` (ER-281), `gs_hftest` | basic, arithmetic |
| `gs_tile_hf2`, `gs_tile_hf3`, `gs_tile_hf4` (ER-324, ER-348, ER-420) | basic, arithmetic, ballot, shuffle |
| the other 13 modules | none |

### 69.2 The change (patch 52)

- `er277_vk.cpp`, start-up: the device's subgroup operations in compute shaders (`VkPhysicalDeviceVulkan11Properties`) are
  read and logged (`[er437] subgroup operations ...`). Each module's needs come from its own OpCapability lines, so a later
  shader is covered without a list to keep. A module that needs a missing one is not created, and the log says so. If
  `gs_tile` cannot be made the Hardware renderer does not start and says why (the existing way to Software).
- `gs_gpu_backend.cpp`: if the HF raster chosen has no pipelines, the next older one that exists is used
  (`gs_tile_hf4`, `hf3`, `hf2`, `gs_tile_hf`), with a log line.
- `PS2X_GS_HW_SUBGROUP_WITHOUT=<basic,arithmetic,ballot,shuffle>` (diagnostic, Unofficial name): as if the device lacked them.

### 69.3 Proofs (15:14-15:43)

| Case (forced on this card) | Not created | Raster / renderer | Replay matrix against Software |
|---|---|---|---|
| nothing missing | 0 | `gs_tile_hf4` / Hardware | 92 of 92 equal (GS thread 1 / check) |
| shuffle missing | 6 | `gs_tile_hf` / Hardware | 138 of 138 equal (0 / 1 / check) |
| ballot missing | 6 | `gs_tile_hf` / Hardware | 46 of 46 equal (1) |
| ballot and shuffle missing | 6 | `gs_tile_hf` / Hardware | one capture, equal |
| arithmetic missing | - | Software, with the reason in the log | 46 of 46 equal (1) |
| basic missing | - | Software, with the reason in the log | one capture, equal |

Check mode 0 mismatches. Fuzzer: 18,000 steps, 0 differences (seed 4371 nothing missing, 4372 shuffle, 4373 ballot and
shuffle). A separate reading of the 24 modules (capabilities and the subgroup instructions used; `needs.py`) names the same
modules as the host's "not created" lines in the four cases where the renderer starts. Watchdog proven 15:14:20; 0
`nvlddmkm` events.

### 69.4 What the fall-back costs (this card; raster / GPU ms, three rounds, minima, the same end VRAM)

| Capture | all operations | without shuffle |
|---|---|---|
| Worshipping Area | 3.19 / 8.04 | 15.88 / 20.94 |
| ER-270 beach 6 | 1.04 / 3.69 | 11.62 / 14.26 |
| ER-141 corridor | 2.04 / 5.08 | 7.71 / 10.96 |
| cutscene (ship) | 2.65 / 5.63 | 13.15 / 16.12 |
| beach (ER-276) | 4.22 / 7.53 | 12.28 / 15.78 |
| ER-280 cutscene 1 | 3.27 / 6.83 | 9.06 / 12.57 |

### 69.5 Not verified / Unofficial

- **Not verified**: any other graphics card. The missing operations are pretended here: the step-down is proven, a real card
  without them is not. No live run.
- **Not covered**: the rasters of patches 37, 48 and 49 also expect every lane of a subgroup to be active (256 pixels per
  workgroup, subgroup sizes that are powers of two). Vulkan does not promise full subgroups unless asked; the start-up
  self-test would catch a wrong picture only where its primitives show it.
- **Unofficial**: `PS2X_GS_HW_SUBGROUP_WITHOUT`, the `[er437]` lines.

### 69.6 Files

- Recomp: `patches/er437_gs_subgroup_check.patch`, `patches/README.md` row 52, this section.
- Patch 52's files: `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp`, `gs_gpu_backend.cpp`. Outside git: `C:\rs\recomp\work_er437\`.

## 70. ER-386: sound S3, the game's sound driver runs (still silent) (sound_design.md) (Sun 13 Dec 2026)

Written by ER-386 (Opus 5.5, high, Ultracode off), Sun 13 Dec 2026, from 19:03 Eastern. Question (`sound_design.md` section 7, card
S3): let the disc's own sound driver run on the emulated IOP and drive the chip: timer interrupts (B3), interrupt masking (B9), command order
(B8), data into the chip's memory, and a recording of all it does for S4. Patch 53, `patches/er386_sound_s3.patch`.

**Short answer: the driver runs.** The timer interrupt comes 238.4 times a second, music, effects and movies included; every bank the game
loads lies in the chip's memory byte for byte; the driver starts notes in Cliff Forest, Disposal Valley and the boat scene. Nothing is heard yet,
on purpose: envelope levels and end flags still read 0 (B10, S4). Movie sound is unchanged. **A script's change of music works** (the boat scene at 150 s), which the design feared
would hang.

### 70.1 The changes

| Part | What |
|---|---|
| Timer interrupts (B3) | A timer started through `SetTimerMode` with an interrupt bit raises its IOP interrupt, and its status shows "compare reached" (0x800) until it is read. The next one is reckoned from the moment this one was due, so the rate does not depend on when the emulator looks. Before, only `SetTimerHandler` callbacks fired, which this driver does not use |
| Interrupt masking (B9) | While the running code has interrupts off (`CpuSuspendIntr`, `CpuDisableIntr`) or is a handler, sound-DMA and timer interrupts wait. A timer whose own line is masked stays pending once; the driver masks it at the end of every tick |
| Command order (B8) | An RPC is the work of an IOP thread (priority 0x19 in this driver, read from its RPC queue). Before its function runs, threads of a higher priority (the tick, 0x17) finish what they have begun |
| Chip memory | 2 MB. Ordinary DMA copies both ways at the start of the transfer (its time is S1's), wraps at the end, and goes on where the last one stopped. Register 0x1AC writes into it too: LIBSD's start puts one silent block at 0x5000 that way. The PCM input's buffers now lie where the console has them (words 0x2000 to 0x27FF) |
| Idle early-out | When no IOP code can run before the end of a slice, the slice only moves the clock. 97 to 99.9 % of all slices |
| Capture | `PS2X_SPU2_CAPTURE=<file>`: every register write, transfer, PCM block and reset with its sample time, and all 2 MB one second after each load (`iop_spu2_capture.h`) |

### 70.2 Proofs

| Proof | Result |
|---|---|
| Tick rate (the capture's own sample times) | 238 or 239 in every full second outside loads, in five runs (260 s the longest). Ticks are 201 or 202 samples apart (15,734 / 66 lines = 201.35); the only others are in loads, where a tick that falls into a long RPC comes up to 5 ms late, and where the driver is closed and started again (after a movie) and stops its own timer for 2 to 4 ticks. No other tick is lost |
| Chip memory against the disc (`bankcmp.py`, the 2 MB pictures of four runs) | system bank (0xAD7F0 bytes), three areas' effects (0x35DF0, 0x3CE20, 0x255F0) and four loads of music (up to 0xB3B60): **0 bytes differ**. Several music entries on the disc hold the same samples |
| The capture is complete (`replay_pcm.py`) | NEWGAME, 260 s: replayed without the game through a second mixer written for this, 12,500,627 stereo samples, 11.6 million values not 0: **0 differ** from the run's recording. Its transfers rebuild every memory picture |
| Movie sound against the disc (ER-384's `proof_movie.py`) | `ERDEMO.PSS` 2,769,920 and `TEXT0.PSS` 5,470,464 stereo samples in full: 0 differ. `EROPEN.PSS`: equal up to 62.59 s, then the known repeat of the ring (67.7). No block late, no `SPU:T/O` |
| Early-out (`PS2X_IOP_IDLE=check`: the original loop runs as well and may find nothing to do) | 1,014,741,666 slices in four runs, **0 wrong**: with the chip in Cliff Forest and Disposal Valley, muted in Disposal Valley and through NEWGAME into the boat scene |
| Sound card open at volume 0 (`PS2X_AUDIO=1`, 80 s, opening movie and title) | no PCM block late; the driver ticks; 0.5 ms of chip work per second of sound |
| Known-answer tests (`ps2_iop_spu2_tests`) | 11 of 11. New: the chip's memory (a bank in and out, the wrap, the silent block); with a small sound driver of our own: the tick rate in slices of 3.4 us to 50 ms, a masked timer line, a sound interrupt held by `CpuSuspendIntr`, 4,000 RPCs that never find the tick half done. With `PS2X_SPU2_DRIVER=0` the last four fail; without the command order (B8) the last one fails. Upstream's four programs pass with the chip off and on |

### 70.3 Cost

Software renderer, standing still, two rounds in turn, 40 s each (`PS2X_IOP_PROF=1`, `cost2.py`). IOP time is on the game thread; "per frame" is at 60 a second.

| | IOP per frame, Cliff Forest | game thread per VBlank | IOP per frame, Disposal Valley | game thread per VBlank |
|---|---|---|---|---|
| Muted, no chip (players today) | 0.61, 0.60 ms | 2.79, 2.71 ms | 1.26, 1.27 ms | 8.96, 8.96 ms |
| Before: the chip as S1 left it (`PS2X_SPU2_DRIVER=0;PS2X_IOP_IDLE=0`) | 0.63, 0.69 ms | 2.73, 3.23 ms (the second in a run of 37 FPS) | 1.29, 1.28 ms | 8.98, 8.97 ms |
| The driver, without the early-out (`PS2X_IOP_IDLE=0`) | 0.93, 0.97 ms | 3.02, 3.08 ms | 1.80, 1.87 ms | 9.29, 9.29 ms |
| **After: the driver with the early-out** | **0.37, 0.36 ms** | **2.41, 2.46 ms** | **0.57, 0.48 ms** | **8.43, 8.44 ms** |
| Muted with the early-out (`PS2X_SPU2=0;PS2X_IOP_IDLE=1`, one run each) | **0.04 ms** | **2.11 ms** | **0.10 ms** | **8.00 ms** |

- The driver itself adds 0.3 to 0.5 ms a frame (0.9 to 1.2 million instructions a second, about 19 ns each); looking for work that is not there cost 0.6 to 1.3 ms, and that is
  gone. With sound on, a frame is now 0.3 to 0.5 ms cheaper than before.
- **The same saving waits for muted runs**: 0.6 to 0.95 ms a frame with `PS2X_IOP_IDLE=1`. It is off there for now; LuciDin
  decides whether it becomes the default for everyone.
- It was that dear because the runtime calls the IOP 0.8 to 1.7 million times a second (3 million in movies).
- Busiest second seen: 1.4 million instructions (Disposal Valley, run dv1), about 0.5 ms a frame. RPCs: 0.01 ms a frame; loads as before.

### 70.4 What the driver asks of the chip (for S4 and S5)

From five captures (title, Cliff Forest twice, the boat scene, Disposal Valley):
- All 48 voices; 15 or 16 samples per area; volumes always fixed; **noise and pitch modulation never on**; three or four envelopes per area.
- The reverb is on for music and effects (core 1, return volume 0x2700), as the design said.
- **The title screen plays nothing**, and the game's code asks for no music there: banks are loaded at an area's start (`func_00163840`) and by scripts
  (`func_00164398`). Walking in Cliff Forest started no effect; menu beeps and sword swings do.
  **Unconfirmed, both:** whether the real game is silent there too. LuciDin is being asked; until then Cliff Forest's music, a menu beep and the sword stand for "title music and footsteps".
- LIBSD uses register 0x1AC at its start (design 2.1 and ER-384 thought the game never did).

S4's hand-over, with the captures' contents and timings: `ER-386_for_S4_ER-387.md` in the dispatcher's notes folder, copied to `C:\rs\recomp\work_er386\docs\`.

### 70.5 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_AUDIO` / `PS2X_SPU2` | as before | without the chip nothing of this card is active |
| `PS2X_SPU2_DRIVER` | `0` | the chip as S1 left it: no ticks, interrupts not held, RPCs at once |
| `PS2X_IOP_IDLE` | `0` / `1` / `check` | early-out off / on (also without the chip) / both ways, differences reported. Unset: on with the chip |
| `PS2X_SPU2_CAPTURE` | a file | the recording for S4. **It holds disc audio: never into git** |
| `PS2X_IOP_PROF` | `1` | a line per second: the IOP's time (one slice in 64 is measured), instructions, ticks |

### 70.6 Not verified / Unconfirmed / Unofficial

- **No comparison with a console or PCSX2**: the tick rate, note times and volumes are the port's own.
- **The captures are from before B10.** The driver believes every voice is free at the next tick, so which voice a note gets may differ from the console.
- **Unconfirmed:** that the real timer counts 66 lines a tick and not 67 (234.8 a second); the transfer time (2 cycles a word, S1's); the whole transfer lands in the
  chip's memory at its start; that the chip's memory outlives an IOP reset; what a masked sound-DMA interrupt does (dropped, as before).
- RPCs are not interrupted by the tick, as they would be on the console; the tick follows at once.
- Not run: the Hardware renderer, voice lines (S2), the other areas, a long session. With the sound card open there was one run, at volume 0: **nobody has
  listened**.
- Costs are from the Software renderer on a PC in normal use.
- **Unofficial:** the switch names, the capture format, "early-out".

### 70.7 Files

- Patch 53 goes on top of patch 50 (made on patches 1-52 and 56; no file in common with 51, 52, 56 and 57). New: `iop_spu2_capture.h` / `.cpp`. No
  generated file changes.
- Outside git, `C:\rs\recomp\work_er386\`: `base\` (the files before), `scripts\` (edits, `cap.py`, `bankcmp.py`, `kons.py`, `usage.py`, `replay_pcm.py`,
  `cost2.py`, the test module's assembler `mkirx.py`, the temporary key presser `er386_keys.py`, not in the patch), `cap\` and `wav\` (disc audio), `logs\`.

## 72. ER-427: window modes and the settings file in the game (Sun 13 - Mon 14 Dec 2026)

Written by ER-427 (Opus 5.5, medium, Ultracode off), Sun 13 Dec 2026, from 19:03 Eastern. Specification:
`docs/launcher_design.md` 2.1 and 3 (ER-345), its card W1. Patch 55, `patches/er345_window_settings.patch`.

**Short answer: the game opens Windowed, Borderless or Fullscreen, on the monitor and in the size asked for, and
Alt+Enter switches while playing; it reads `ringsmith.ini`.** With nothing set it opens where it always did, with the same
start-up log. LuciDin ran every mode on
both monitors on Sun 13 Dec: "All looked right".

### 72.1 How it is built

| Part | File (in the tree's `ps2xRuntime/src/lib`) | What it does |
|---|---|---|
| Window | `er345_window.h` / `.cpp` | the three modes through GLFW, size, monitor, Alt+Enter, a monitor that goes away, the pointer, the screen kept on |
| Placing | `er345_window_place.h` | numbers only: which monitor, centred, made smaller to fit |
| Settings | `er345_settings.h` / `.cpp` | finds the file, puts its good values into the variables that are not set; `file()` gives ER-430 the key bindings |
| Shared with the launcher | `ringsmith/ini.*`, `ringsmith/setting_values.*` | the same bytes as `tools/launcher/src/core`; `setting_values.*` was cut out of the launcher's `settings.*` for this |
| Changed | `main.cpp`, `ps2_runtime.cpp`, `ps2_pad.cpp`, `ps2_host_kbm.*`, `CMakeLists.txt` | the reader runs first in `main`; three hooks at the window; the Enter of Alt+Enter is not START; a getter for "the F1 panel is open" |

| Variable | Values | File key |
|---|---|---|
| `PS2X_WINDOW_MODE` | `windowed`, `borderless`, `fullscreen` | `[window] mode` |
| `PS2X_WINDOW_SIZE` | `1280x960`: the picture's area in pixels; too large = made smaller in the same shape | `[window] size` |
| `PS2X_WINDOW_MONITOR` | `primary`, or the monitor's top-left corner, `1920,0` | `[window] monitor` |
| `PS2X_SETTINGS` | the settings file | |

As soon as one of the three window variables is set, the others count as `windowed`, `640x448`, `primary`.

### 72.2 What to know

- **The file is read in two cases only**: `PS2X_SETTINGS` names it, or the program is started without arguments (then the one
  beside the program, with the game's folder from `[game] files`). `run_live.ps1` also clears `PS2X_SETTINGS` and the window
  variables.
- **The game's list holds only what the game uses.** The launcher shows a setting when its variable's name is in the exe, so
  a name listed too early would put a dead control on the page. ER-428 and ER-389 add theirs when they work.
- **raylib is not told of the mode.** With its own full-screen flag set its size callback stops, and the presenter would draw
  at the old size.
- Alt+Enter from the window goes to the monitor the window is on, and back to the same place and size. Nothing is saved.
- Fullscreen is the desktop's own mode, and minimises when it loses the focus; Borderless stays. Neither has a close button:
  Alt+F4.
- The pointer is hidden in both full modes while the window is in front and the F1 panel is closed.
- With a window setting given, Windows does not turn the screen off while the game is not minimised. Without one that stays as
  it was, except in Fullscreen, where GLFW does it.

### 72.3 Proof

| Check | Result |
|---|---|
| Offline tests (`tools/recomp/er345_tests.cpp`, the tree's own sources; the parser compared with the launcher's byte for byte) | 6,927 checks, 0 failed: the launcher's first file, bad, empty, newer, broken, locked and missing files, a variable against the file, a path given = no file looked for, placing for 6,700 sizes |
| The launcher's own tests after the split | 472 checks, 0 failed |
| Automatic runs on an invisible Windows desktop (Software, no input, `deskrun.py`) | each mode on each monitor: outer and inner place, frame, topmost flag as designed; Alt+Enter there and back three times; 1440 x 1080 becomes 1324 x 993 on a 1080 line monitor; 144 Hz kept in Fullscreen |
| Nothing set, 40 s, against the exe before (patches 1-52 and 56) | the window at 2012,69 (picture at 2020,100) in both; stdout and stderr equal but for times and the two function places of the `[kbm]` line; 59.9 FPS in both |
| `ringsmith.ini` beside the exe | started by path: not seen, window as always; without arguments: read, the game starts from its folder; a variable beats it |
| Without arguments and without a file | one line names the place looked at, then the message of always |
| The launcher with this exe | Window, Window size and Monitor appear by themselves |
| Live run L1 (LuciDin, Hardware, 20:08:53 to 20:23:42, free-look on, the exe of 19:11 = this patch) | window and Borderless, then Fullscreen at 144 Hz on the second monitor; Borderless, then Fullscreen at 180 Hz on the main one: every place and size in the log as designed, 9 switches with Alt+Enter; on Alt+Tab Borderless stays, Fullscreen minimises and comes back; the pointer was held and let go 45 times, also after Alt+Tab, in the window, Borderless and Fullscreen; 60 FPS (median) in starts 1 to 3; no GPU fault. LuciDin: "All looked right" (asked about flashes, places, the pointer, clicks and mouse look) |

### 72.4 Not verified / Unconfirmed / Unofficial

- **Not verified**: a monitor unplugged while playing (the code is there, no run); the start without a second monitor (the
  choice of place is tested offline only); monitors with different scaling; `PS2X_KBM=old` with Alt+Enter; a screen that
  stays on for hours with a pad only; trees 2 and 3 (the patch applies there in a dry run).
- **Not covered by the live run**: free-look in Fullscreen on the main monitor (start 4 was 9 seconds at the start of the game); free-look off in a full mode: the hidden pointer is then not held (by design), so a click could land on the other monitor.
- **Unofficial**: every name in the new files, `PS2X_WINDOW_*`, `PS2X_SETTINGS`, the run tags.

### 72.5 Files

- Recomp: this section, `patches/er345_window_settings.patch` and its row, `README.md` ("Window settings"), `docs/controls.md`,
  `docs/launcher_design.md` (2.1, 5), `tools/launcher` (`setting_values.*`, `settings.*`, `CMakeLists.txt`, `README.md`),
  `tools/recomp/er345_tests.cpp`, `build_er345_tests.bat`, `run_live.ps1`.
- Outside git: `C:\rs\recomp\work_er427` (`scripts\deskrun.py` = the game on an invisible desktop, `batch1.sh`, `live.ps1`,
  `make_patch55.sh`; `boot` = hard links to the game files with empty cards of its own).

## 74. ER-435: looking up and down to 85 degrees, an option (Sat 12 Dec 2026)

Written by ER-435 (Opus 5.5, high, Ultracode off; in ER-429's session), Sat 12 Dec 2026, from 16:41 Eastern. Specification:
`docs/input_design.md` 3.6 (card K5). Patch 57, `patches/er435_look_limit.patch`.

**Short answer: `PS2X_LOOK_LIMIT=75` lets the view go to 75 degrees up and down (85 at first; LuciDin set the top to 75 after
his check, 74.5), for mouse, keys and pads; unset it
is the game's own 57.3 degrees, to the bit.** Nothing is missing in the pictures taken at 85 degrees. LuciDin's live check is still
to come (none on Sat 12 Dec).

### 74.1 The change

- The game limits the pitch with two constants in `func_00119FE0`: +1.0 loaded at 0x11AFF0, -1.0 at 0x11B014.
  `tools/recomp/er435_look_limit.py` makes the generated C++ load `er_free_look::g_lookLimitBits` there instead. The three
  build scripts run it before every build; it does nothing twice, nothing without patch 57, and `--undo` gives the
  generated file back byte for byte.
- Patch 57 (`er_free_look.h` / `.cpp`, `er_free_look_install.cpp`): the value, the setting, mouse look with the same limit.
  If an exe was built without the script, the option says so in the log and stays at 57.
- 57 to 75 (85 until LuciDin's check, 74.5).

### 74.2 Proof

| Check | Result |
|---|---|
| The generated lines 0x11AFEC to 0x11B02B, as generated and as prepared, compiled side by side (`snippet_test.py`) | 6,000,014 pitches (all special floats, random bits, +-2.0): 0 differ with nothing set; at 85 none past the limit, none inside it changed |
| `er429_kbm_tests.cpp` with the new `testLimit` | 6,631 checks, 0 failed; ER-429's live recording replays with 0 differences |
| In the game, unset: LuciDin's route from L1 on an exe with the original generated file and one with the prepared file | 2,073 walking steps, 0 differ (view, rings, charge, buttons, every guard; `cmp_runs.py`); those steps look 39 degrees down and 49 up, so the limit itself is covered by the row above, not by this one |
| Pictures at 85 up and down, four directions (Hardware) | save rooms Cliff Forest, Tower of Storms, Waterfall Cavern, Magic Laboratory, Disposal Valley; Worshipping Area at the bridge, on it and beyond: floor, ceiling, walls and sky complete; sword and magic work at 85 up and down |
| HP falling by 2 a second in Disposal Valley in those runs | the place's own: the same steps (1,428 and 1,488) with the option unset |
| Black between the planks of the bridge | the chasm, black at a normal angle too |
| Live run with LuciDin | 74.5 |

### 74.3 Slow when looking down in the Worshipping Area (not this option's doing)

Milliseconds per frame by angle below level, standing at the start of the bridge, Hardware renderer, GPU-bound:

| Run | Direction | level | 30 | 45 | **57 (as shipped)** | 61 | 65 | 69 | 73 | 77 | 81 | 85 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **S2, Sun 13 Dec, 21:02, quiet PC** | yaw -1.6 | 20 | 21 | 48 | **83** | 83 | 136 | 93 | 194 | 151 | 126 | 93 |
| | yaw 0.0 | 18 | 19 | 19 | **81** | 204 | 159 | 105 | 227 | 170 | 136 | not reached |
| S1, Sat 12 Dec, 17:58 | yaw -1.6 | 21 | 25 | 54 | 85 | 87 | 145 | 99 | 202 | 159 | 133 | 97 |
| | yaw 0.0 | 20 | 21 | 20 | 85 | 214 | 167 | 110 | 238 | 179 | 144 | 101 |

S2 came after 10 minutes without a game, a recording program, a compiler or another card's run, and none started while it
ran. S1 had partly run beside two runaway link jobs (from 18:00); they cost it about 5 %, and the slowness itself was
there before them (P1, 17:48-17:54). So the port drops to about 12 FPS there at the angle the game allows today; the
option makes views reachable that cost up to 2.8 times as much. It depends on the direction: 0.3 radians further left the
same 57 degrees cost 19 ms. The cause was not looked for.

GS capture of the slow view at 57 degrees (yaw -1.6, 82 ms per frame live, 1 frame, 1,188 ops):
`E:\Claude\Project Ringsmith\captures\gs\er435_down57\gs_20261213_211001_0.er142gs` (end VRAM SHA-256 `51f661ea...`).

### 74.5 LuciDin's check (Tue 15 Dec 2026, 17:25-17:27)

Hardware, free-look on, the limit at 85, his Xbox pad beside keyboard and mouse: the view at the top for 155 steps and at
the bottom for 100, the pad's look buttons used (122 reads), a conversation or object view (102 locked steps), 60 FPS
but for the known slow view. LuciDin: **"Let's cap it at 75"**, and "there was a lag spike when looking straight down on the
wooden bridge at the worship area" (74.3, already slow at 57). So the top is 75 (patch 57 changed, the row's hash). The
recording replays offline with 0 differences: `E:\Claude\Project Ringsmith\captures\kbm\er435_L1_kbm.txt`.
Not run, and not wanted (LuciDin, 31 Dec 2026: "Yes, close it"): free-look off with the keys and the pad only.

### 74.4 Not verified / Unofficial

- Not verified: areas other than those named; the pictures at 75 (those were taken at 85, which includes it); free-look off; magic against
  enemies from steep angles; scripts that turn the view from a steep angle.
- Every name in the patch is Unofficial.

## 75. ER-254: link-time code generation (PS2X_RUNTIME_LTCG) for today's runtime (Sat 12 Dec and Thu 31 Dec 2026)

Written by ER-254 (12 Dec: Opus 5.5, high; 31 Dec: Opus 5.6, high; Ultracode off), 12 Dec 17:50-21:25 and 31 Dec 13:32-15:51 Eastern.
Question (handoff ER-254; spikes 27.5, 50, 63): what does LTCG save on the game thread today, are the results still the same, and why
did it make the FromSoftware logo draw 12 % slower in November? Turning it on by default is LuciDin's ruling.

**Short answer:** it links again (patch 58) and gives the same results, but it saves nothing worth having: 7.03 ms per
frame without and 7.04 with it in the heaviest stretch of an unattended Hardware run, 3.82 against 3.77 in a lighter one. Three
quarters of the game thread's work is code it does not cover: the translated VU1 programs (42 %) must stay out of it, and the game's own
recompiled code (33 %) was never in it. The logo's 12 % is 2.3 % today. **Recommendation: leave it OFF everywhere; keep patch 58, so that
nobody falls into the endless link again.**

### 75.1 The option as it stood no longer linked; the cure (patch 58)

- 12 Dec, `PS2X_RUNTIME_LTCG=ON`, sources of patches 1-52 + 56: `er142_gs_replay` and `er139_vu1_tests` linked, but `ps2EntryRunner`
  and `er139_vu1_replay` did not end in 3 h 23 min (about 48,000 s of CPU and 6.9 GB each) and were stopped. Only these two contain
  the generated VU1 programs, which since ER-379 hold `runHomes` (over 30,000 instructions in one function); the last LTCG builds
  (26-28 Nov) are older than that.
- Patch 58 (`er254_ltcg_vu1.patch`, `CMakeLists.txt` only): `ps2_runner_vu1` stays out of `/GL`. The option stays OFF by default;
  without it the build is the same as before. All of `ps2_runtime` is still compiled with `/GL`.
- Slip: the two endless links ran beside other cards' work from 18:00 to 21:24 on 12 Dec. Since then every build here has a time limit.

### 75.2 Build cost (both builds from one copy of tree 1's sources of 31 Dec: patches 1-53, 55-57, 59-63, 65, plus the event player for unattended runs)

| Link, seconds (ninja's log; both builds ran at the same time) | without LTCG | with LTCG |
|---|---|---|
| `ps2EntryRunner` | 10.9 | 51.6 |
| `er142_gs_replay` / `er139_vu1_replay` / `er139_vu1_tests` | 0.9 / 0.9 / 1.3 | 25.7 / 18.1 / 26.1 |
| exe size of the game | 41,103,360 | 41,031,680 |

With LTCG every link generates the runtime's code again, so a change of one file costs the whole link too.

### 75.3 The same results

| Check | Result |
|---|---|
| GS replays in Software, 53 captures x GS thread 0 / 1, both builds | 106 of 106 equal (end VRAM and presented frames) |
| 13 VU1 captures x translated / interpreter / interpreter without the fast paths / check mode, both builds | 104 replays, 0 differences; check mode 0 mismatches, 0 bookkeeping-only |
| VU1 helper tests, plain and `ER260_EXHAUSTIVE=1` (8 min) | the same output in both builds: 57 of 58, the known failure (`MSCAL can start a VU1 XGKICK program ...`, GS thread on); 58 of 58 with `PS2X_GS_THREAD=0` |

### 75.4 Speed

31 Dec, 15:30-15:50, both builds by turns, the machine's load 2 % (median) and 8 % at most, own runs included.

| Unattended game run, Hardware, hidden desktop, two runs of 60 s per build: game thread CPU per frame | without LTCG | with LTCG |
|---|---|---|
| the heaviest stretch, 39-42 s (60 FPS) | 6.99, 7.07 ms | 7.04, 7.04 ms |
| the lighter stretch, 42-60 s (60 FPS) | 3.81, 3.83 | 3.77, 3.77 |
| GS thread, the same stretches | 4.23, 4.29 / 1.97, 1.96 | 4.32, 4.32 / 1.98, 1.97 |

| VU1 replays (six captures, one pinned core, two rounds of five passes) | without LTCG | with LTCG | |
|---|---|---|---|
| translated programs (what the game runs) | 3.752 ms per frame | 3.831 | +2.1 % (slower on all six) |
| interpreter | 95.72 | 87.24 | -8.9 % (faster on all six) |

- The route is ER-435's tour of save 6 on `p.ps2`. Its heaviest stretch is half as heavy as Worshipping Area (about 14 ms); a gain of the
  size seen here (at most 1.3 %) would be under 0.2 ms there (an estimate, Unconfirmed).
- **What the work consists of** (400 samples per second, one Software run without LTCG, 38-41 s, waiting left out): VU1 programs 42 %, the
  game's recompiled code with its memory access 33 %, the GS front end 16 %, IOP 5 %, VIF1 and DMA 4 %. LTCG covers the last three.
- **A first round in Software was not usable for the heavy stretch** (12.20 and 12.34 ms): the game thread spins there on the slow GS
  thread, and `[fps]`'s `game_ms` counts that as CPU (5.0 ms per frame in the profile, spinning or asleep). Game-thread costs should
  be compared with the Hardware renderer.

### 75.5 The FromSoftware logo

GS replays in Software, one pinned core, GS thread off, medians: the logo 409.97 -> 419.38 ms (+2.3 %), Worshipping Area 36.83 -> 36.31
(-1.4 %), the corridor 39.18 -> 39.43 (+0.6 %), a cutscene 62.55 -> 62.51 (-0.1 %). So November's 12 % is mostly gone. Why it was there was
not looked for: the option brings nothing to weigh it against, and players run the Hardware renderer.

### 75.6 Decision table

| Who builds with LTCG | Gain on the game thread | Cost | |
|---|---|---|---|
| nobody (as today, the default) | - | - | **recommended** |
| only the exe for players and live tests | -0.05 to +0.01 ms per frame | 41 s more per link; the players' exe is then not the one the cards test | |
| every card's build | the same | 41 s more per game link, 17 to 25 s more per tool link, at every change | |

DISP-16's line for "worth it" was 0.3 ms per frame. Turning it on would be LuciDin's ruling; nothing is changed here.

### 75.7 Not verified / Unconfirmed / Unofficial

- **Not verified**: NEWGAME and a fight (the key script for NEWGAME stopped in a menu: 0.4 ms per frame, no 3D); Worshipping Area itself; the
  GS replays through the Hardware renderer with the LTCG exe (the renderer's self-test passed in both of its runs); a live run.
- **Unconfirmed**: that `runHomes`' size alone makes the link endless (the build without `/GL` for those files links; no smaller cut was
  tried).

### 75.8 Files

- Recomp: `patches/er254_ltcg_vu1.patch` (58), `patches/README.md` row 58, this section.
- Outside git, `C:\rs\recomp\work_er254`: `src64\` (the source copy), `off64\`, `ltcg64\` (the builds), `run\`, `run_ng\` (boot folders with
  their own cards), `scripts\`, `results\`, `logs\`. Tree 1 was only read.

## 76. ER-387: sound S4, music and effects are heard (sound_design.md) (Sun 13 - Mon 14 Dec 2026)

Written by ER-387 (Opus 5.5, high, Ultracode off), from Sun 13 Dec 2026, 23:09 Eastern. Question (`sound_design.md` section 7, card S4): give the sound
chip its 48 voices, so that what the game's own driver plays (spike 70) is heard, and let the driver read back envelope levels and end flags (B10).
Patch 59, `patches/er387_sound_s4.patch`.

**Short answer:** **music and effects are heard, and LuciDin calls them right** ("Music and FX worked well", listening run of Mon 14 Dec 2026, 02:08).
Cliff Forest's and Disposal Valley's music, menu beeps, the sword and magic play through the chip; the driver frees its voices as on the console. Movie sound is unchanged.
Spoken lines are still silent (S2, ER-385), and everything is dry until the reverb (S5, ER-388).

### 76.1 The voices (new `ps2xIOP/src/emulator/core/iop_spu2_voice.h` / `.cpp`)

| Part | What |
|---|---|
| ADPCM | 16-byte blocks of 28 samples, five prediction filters, shift; the history runs on over a loop |
| Pitch | 0x1000 = 48,000 samples a second, at most 0x4000 |
| Interpolation | the chip's 4-point table (512 values) |
| Envelope | attack, decay, sustain, release as level steps some samples apart; linear and exponential; level 0 to 0x7FFF |
| Loops | a block with the start flag sets the loop address; after a block with the end flag the voice jumps there and its end flag is set; without the repeat flag it also falls silent |
| Keys | key-on: level 0, start address, loop address = start, end flag cleared; key-off: release. They take effect at the sample at which the driver writes them |
| Mix | voice volumes, the gates per voice (0x188 to 0x192), the mixer (0x198), core 0 through core 1, main volume, one 16-bit limit per sum; the movie input goes into the same sum |
| **Read back (B10)** | envelope level 0x00A, end flags 0x340 / 0x342, loop address 0x1C4, current address 0x1C8 |

- **A voice nobody hears runs on through its data.** The driver frees a voice when its end flag is set **and** its level is 0, and a released note usually reaches level 0
  first. Such a voice only follows its block flags, without decoding.
- Our own code from public hardware notes: Martin Korth's "psx-spx" (the PS1's chip; the SPU2 is two of them with more memory) for blocks, pitch, table,
  envelope steps and flags; ps2tek for the SPU2's register places. Both sites have no robots file (checked 13 Dec 2026) and no terms against it. The mirror
  `psx-spx.consoledev.net` names ClaudeBot as disallowed and was not read. No emulator's source was read.
- Left for S5: reverb, volume sweeps, noise, pitch modulation, the SPU2 interrupt. The game uses neither noise nor pitch modulation (70.4); the log says so once if it does.

### 76.2 The replay (`ps2_iop_spu2_replay <capture> [<out.wav>]`)

Plays a `PS2X_SPU2_CAPTURE` file through the same chip without the game: 260 s in about one second. It prints a hash of all samples, the peak, how many values
stand at the limit, and whether every 2 MB picture in the capture equals the chip's memory. Built with the IOP tests (`PS2X_IOP_BUILD_TESTS`). It obeys
`PS2X_SPU2_VOICES=0`: what is left is the movie input alone.

### 76.3 Proofs

| Proof | Result |
|---|---|
| Known-answer tests (`ps2_iop_spu2_tests`) | **20 of 20**. New, nine: decoding of every filter and shift against values worked out by hand; the table, and its weights coming out of a single sample; envelopes (the game's own attack 0x80FF and releases 0x0B, 0x0C, 0x29 to the sample); length, end flag and silence of a one-shot at seven pitches; loops; keys; volumes, gates, both cores and 48 loud voices at the limit; **600 random notes against a second model** written sample by sample from the notes (1.8 million samples, levels and end flags); a busy tune cut into slices of 1 to 3 and of up to 800 samples: the same. With `PS2X_SPU2_VOICES=0` the seven that need voices fail |
| New captures, made after B10 | Cliff Forest (`cf1`, 119.8 s), Disposal Valley (`dv1`, 130.4 s), NEWGAME with the story movie and the boat scene (`new1`, 260.8 s) |
| A capture replays identically twice | all three, by hash |
| **The replay equals the run's own recording** | 5,751,678, 6,259,979 and 12,519,753 stereo samples: **0 differ** |
| Movie sound against the disc, voices on (`proof_movie.py`) | `TEXT0.PSS` in full: 5,470,464 stereo samples, **0 differ**. The opening was skipped with Start after 8.1 s: equal up to there, then the known repeat of the ring (67.7) |
| What is in them | the menu beep (sample 0x5010), Cliff Forest's music, the sword (0x37EA0, Triangle), magic (0x71A20, Square); Disposal Valley's music and its area sounds; the boat scene's music and effects from 150 s |
| Pitches | the notes stand on semitones of 44,100 Hz samples (0x0EB3 = 44.1 / 48, 0x0C5C three semitones below, 0x1080 two above) |
| LuciDin's ears | Listening run L1 / L2 (Mon 14 Dec 2026, 02:08 to 02:15, Hardware, sound card at full volume; title, menus, Cliff Forest, Disposal Valley and the areas around it): **"Music and FX worked well, but voices didn't"**; voices = characters' spoken lines (S2; the driver started no stream in either capture). Cliff Forest ran at 58 to 60 FPS in all of its 95 seconds; no block late |

- 5 to 9 voices sound at once. The driver now lets notes end: it needs 11 to 42 % fewer instructions than with the silent chip, which told it that every voice was free.
- **Loud moments reach the limit** for a few samples: an effect at full volume on a loud bar of music (Cliff Forest 300 values in 70 s, the boat scene 400 in 110 s). The volumes are
  the game's; whether the console's sum limits in the same place is not known.

### 76.4 Cost

Standing still, 36 to 38 s each, on a quiet PC (Mon 14 Dec 2026, 03:46 to 04:27; no other program used more than 0.05 of a core), `cost2.py`. "Before" is the same build with
`PS2X_SPU2_VOICES=0`. IOP time is on the game thread, per frame at 60 a second; two rounds where two numbers stand.

| Software renderer | Voices heard | IOP per frame, before | after | game thread per VBlank, before | after |
|---|---|---|---|---|---|
| Cliff Forest | 9.1 | 0.31, 0.39 ms | 0.42, 0.36 ms | 2.40, 2.40 ms | **2.47, 2.47 ms** |
| Disposal Valley | 5.5 | 0.46, 0.46 ms | 0.39, 0.43 ms | 8.29, 8.28 ms | **8.12, 8.16 ms** |
| A busy place (the newest save on tree 2's card) | 23 | 0.49, 0.58 ms | 0.67, 0.73 ms | 3.04, 3.03 ms | **3.17, 3.16 ms** |

| Hardware renderer (the default) | muted, no chip (players today) | sound | FPS with sound |
|---|---|---|---|
| Cliff Forest, game thread per VBlank | 3.24 ms | **2.93, 2.93 ms** | 60 in every second |
| Disposal Valley | 8.07 ms | **7.18, 7.18 ms** | 60 in every second |
| The busy place | 3.28 ms | **3.14 ms** | 60 in every second |

- **The voices cost 0.07 ms a frame in Cliff Forest and 0.13 ms with 23 voices; in Disposal Valley the driver saves more than they cost** (0.64 instead of 1.10 million instructions a
  second, because notes now end). The chip's own work is 4.2 to 12 ms per second of sound (0.07 to 0.2 ms a frame).
- **With sound on a frame is 0.1 to 0.9 ms cheaper than muted**: the IOP's early-out is on with the chip only (70.3).

### 76.5 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_AUDIO` / `PS2X_SPU2` | as before | sound is still off unless asked for: without the chip nothing of this card is active |
| `PS2X_SPU2_VOICES` | `0` | back to the silent driver: no voices, levels and end flags read 0 (the chip as spike 70 left it) |
| `PS2X_SPU2_PROF` | `1` | now also the mean number of voices heard |

### 76.6 Not verified / Unconfirmed / Unofficial

- **No comparison with a console or PCSX2.** The proofs are our own arithmetic, the public notes and LuciDin's ears.
- **Everything is dry.** The console adds a reverb to music and effects (S5), so it should sound fuller there.
- **Unconfirmed (the notes leave it open):** that the PS2's chip interpolates and steps its envelopes exactly as the PS1's; rounding down after each product and of
  negative predictions; the start delay of a note (none here); that a new note starts with an empty history; which sample an envelope step belongs to; filters above 4; that any write to
  0x340 clears the end flags; that bit 14 of 0x19A silences voices only; the order of the limits in the mix.
- The title screen is silent on the PS2 too (LuciDin, Mon 14 Dec 2026); 70.4's open point is settled.
- **Unconfirmed against the console:** that walking makes no sound (70.4; LuciDin wants to check it in PCSX2); NEW GAME starts its movie without a menu sound.
- Not run: voice lines (S2), a long session.
- **Unofficial:** "dry", "replay", the switch name, the run tags.

### 76.7 Files

- Patch 59 goes on top of patches 53 and 56 (`ps2xIOP` only; no generated file changes; CMake runs again for one new file). New: `iop_spu2_voice.h` / `.cpp`,
  `tests/iop_spu2_replay.cpp`.
- Outside git, `C:\rs\recomp\work_er387\`: `base\` (the files before), `scripts\` (the edits, `levels.py`, `same_wav.py`, `notes.py`, `batch1.ps1`, `cost.ps1`, `gpu_busy.ps1`; the temporary key
  presser `er387_keys.py`, not in the patch), `cap\` and `wav\` (**disc audio**), `refs\` (the two public documents), `docs\ER-387_for_S2_ER-385_and_S5_ER-388.md` (the hand-over).

## 77. ER-428: picture options: shape, filter, vsync (Mon 14 Dec 2026)

Written by ER-428 (Opus 5.5, medium, Ultracode off), Mon 14 Dec 2026, from 00:30 Eastern. Specification:
`docs/launcher_design.md` 2.2 (ER-345), its card W2. Patch 60, `patches/er428_picture_options.patch`.

**Short answer: the picture has a shape (4:3, square, stretch), a filter (sharp, smooth, crisp) and vsync, from a variable,
`ringsmith.ini` or the launcher, and costs at most 0.02 ms more than before.** With nothing set it is the old picture in every
pixel. LuciDin on the filters and shapes, from pictures of the title screen: "Yes, all right".

### 77.1 How it is built

| Part | File (in the tree's `ps2xRuntime/src/lib`) | What it does |
|---|---|---|
| Picture | `er345_picture.h` / `.cpp` | reads the three settings, draws the picture, vsync, the test switches |
| Numbers | `er345_picture_place.h` | where the picture goes; when the 60 FPS timer must help vsync. No window, tested offline |
| Changed | `ps2_runtime.cpp` (5 lines), `er345_settings.cpp` (the list), `CMakeLists.txt` | with nothing set the presenter's own lines draw the picture |

| Variable | Values | File key |
|---|---|---|
| `PS2X_ASPECT` | `4:3`, `square` (as unset), `stretch` | `[video] aspect` |
| `PS2X_FILTER` | `sharp` (as unset), `smooth`, `crisp` | `[video] filter` |
| `PS2X_VSYNC` | `1`, `0` (as unset) | `[video] vsync` |

Tests only: `PS2X_PICTURE_LOG=1` (a line a second: draws, their spacing, for how many draws each game picture stayed),
`PS2X_PICTURE_SHOT=<seconds>,<file.png>`, `PS2X_PICTURE_KEYS=1` (F6 shape, F7 filter, F8 vsync while playing).

### 77.2 What to know

- **4:3 is the TV's shape, whatever size the game's picture has**: a larger picture (ER-218) needs no change. The wide view
  (ER-445) is one more entry of `Shape`, with 16:9 in `place()`.
- **Smooth and crisp are one shader**, which stops at the middle of the picture's last texels: the picture fills 448 of the
  texture's 512 lines, and plain bilinear would pull in the black below. If it does not compile, both are plain bilinear.
- **Crisp** mixes two texels only in the window's one pixel that their border crosses. At exactly 2x it is the sharp picture;
  in a window smaller than the picture it is smooth.
- **With vsync the loop waits until its last picture is out** (`glFinish`, `waitForSwap`). Without it the driver takes pictures
  ahead: two or more refreshes of delay instead of one (77.5).
  The draw that fetches a new game picture may then take two refreshes, so the loop draws 120 to 180 times a second at 180 Hz.
- **Vsync** takes the 60 FPS timer away, so the loop runs at the monitor's rate. Where the driver does not wait (a minimised
  window, monitors that sleep or are dimmed, the driver's own setting) the loop would run free at some 3,000 draws a second: the timer
  comes back within 0.3 s and vsync is tried again every 10 s.

### 77.3 Proof

| Check | Result |
|---|---|
| Offline (`tools/recomp/er345_picture_tests.cpp`: places, the vsync guard with made-up clocks) | 131,239 checks, 0 failed |
| With the graphics card (`--gpu`, a made-up picture, 9 window sizes from 401 x 299 to 2560 x 1440) | 318 checks, 0 failed: nothing set, or square and sharp = the presenter's lines of always in every pixel; 72 shape / filter / size pairs within 2 of 255 of the same filter computed on the processor; the bars black, no dark last line; crisp at 2x = clean 2 x 2 pixels |
| Settings reader (`er345_tests.cpp`) | 6,929 checks, 0 failed |
| Nothing set, 40 s on a hidden desktop, against the exe before (patches 53 and 57 without this one) | same window, stdout and stderr equal but for times and the two function places of the `[kbm]` line; 60.0 FPS (median) in both. Patches 53 and 57 against the exe of ER-427: equal too, but for `yet sif hasn't been init`, which earlier cards saw come and go between runs |
| Title screen, 1920 x 1080, all nine pairs (outside git, `work_er428\shots`) | as designed |
| The launcher with this exe (`--supported`) | Picture shape, Scaling and Vsync appear by themselves |
| Live run L1 (LuciDin, Hardware, 13:27 to 13:36, beside another project's load; the build before the wait of 77.2) | vsync on: 144.0 draws a second in Borderless on the second monitor, 180.0 in Fullscreen on the main one, 60.0 in Fullscreen with the second monitor at 60 Hz (put back to 144 Hz after it). LuciDin: "Noticeable screen tearing on Run 3, first F8": that press turned vsync off |
| Live run L2 (LuciDin, Hardware, 13:49 to 13:51, this patch, Fullscreen, 180 Hz) | vsync on, without the wait, off, on again at one spot in the game: 60, 50-60, 48-60, 60 FPS; no GPU fault |
| Filters and shapes | LuciDin looked at pictures of the title screen (1920 x 1080), not in the game: no F6 or F7 is in the log of either run |

### 77.4 Cost (RTX 3050, the card's time for one picture, middle of 400)

| Window | sharp | smooth | crisp |
|---|---|---|---|
| 1280 x 960, 4:3 | 0.032 ms | 0.034 | 0.033 |
| 1920 x 1080, 4:3 | 0.039 | 0.047 | 0.043 |
| 3840 x 2160, 4:3 | 0.125 | 0.142 | 0.126 |

Stretch adds 0.01 ms at 1920 x 1080. With vsync the picture is drawn 144 or 180 times a second instead of 60.

### 77.5 Vsync at 60, 144 and 180 Hz

By calculation (`work_er428\scripts\vsync_model.py`: the game at 59.94 fields, a composed window, no delay of the driver's own):

| Monitor | off: pictures lost a minute, delay | on: lost, delay | on: how long a picture stays |
|---|---|---|---|
| 60 Hz | 187, 23.6 ms | 0, 24.0 ms | 16.7 ms |
| 144 Hz | 35, 11.9 ms | 0, 9.4 ms | 13.9 ms (60 %) or 20.8 (40 %) |
| 180 Hz | 34, 13.1 ms | 0, 7.3 ms | 16.7 ms |

Measured, from the draw to the swap (the test program's `--vsync`, middle of 540 draws, two rounds each):

| Where | without the wait | with it (as the game does) |
|---|---|---|
| 144 Hz, hidden desktop, window and whole monitor, 14:14 | 14.1 to 14.4 ms | 7.0 ms |
| 180 Hz, hidden desktop, window and whole monitor, 14:15 | 11.2 to 11.5 ms | 5.6 ms |
| L1, window on the 144 Hz monitor | 14.1, 14.2 ms | 7.0 ms |
| L1, whole 180 Hz monitor, visible | 21.1, 27.5 ms | 5.6 ms |

L1's rows were taken beside another project's game and build, the others beside the desktop's own load (dwm 19 to 27 % at low
clock). Why the visible 180 Hz monitor had more pictures waiting was not looked into. The wait costs the window's thread 3 to 27 %
of one processor core (1 to 9 % without it).

**Beside a GPU-bound view** (the bridge of spike 74.3, its capture replayed 60 times on the Hardware renderer while the test
program draws at 1920 x 1080 and 180 Hz; watchdog on; beside the same desktop load; two rounds each, 14:16 to 14:17):

| The window | Middle of the replay time |
|---|---|
| none | 151.7, 152.2 ms |
| vsync off (60 draws a second) | 154.2, 157.9 ms |
| vsync on, without the wait | 162.7, 159.7 ms |
| vsync on (as the game does) | 168.1, 161.5 ms |

So at 180 Hz vsync costs about 3 to 9 % there, mostly the more frequent drawing; the wait's part is 1 to 3 %, no more than the
two rounds differ. The replay is slower than the live view (82 ms), so the percentages count, not the milliseconds.

**Reading.** 60 and 180 Hz show every game picture for the same time; 144 Hz cannot (2 or 3 refreshes in turn), but loses none.
Without vsync a Fullscreen picture tears (LuciDin, L1).

### 77.6 Not verified / Unconfirmed / Unofficial

- **Not verified**: the filters and shapes by LuciDin in motion; F6 and F7 on a real keyboard (they work when posted to a hidden
  window); the frame rate at a GPU-bound spot in the live game (only the replay above); a window across two monitors; a monitor with variable refresh; other graphics cards.
- **Unconfirmed**: that a TV showed exactly 4:3. By the video timing the 640 x 448 picture would be about 2.6 % narrower.
- **Seen, not looked into**: the top-left 64 x 2 pixels of the title screen are dark on white, with nothing set too.
- **Unofficial**: every name in the new files and the `PS2X_` names above.

### 77.7 Files

- Recomp: this section, `patches/er428_picture_options.patch` and its row, `README.md` ("Picture settings"), `docs/controls.md`,
  `docs/launcher_design.md` (5), `tools/recomp/er345_picture_tests.cpp`, `build_er345_picture_tests.bat`, `er345_tests.cpp`,
  `tools/launcher/src/core/settings.cpp` (a comment).
- Outside git: `C:\rs\recomp\work_er428` (`scripts\deskrun.py`, `desktool.py`, `batch1.sh`, `live.ps1`, `rate.ps1`,
  `rate_guard.ps1`, `vsync_model.py`, `make_patch60.sh`; `shots`, `logs`).

## 78. ER-385: sound S2, the characters speak (sound_design.md) (Mon 14 Dec 2026)

Written by ER-385 (Opus 5.5, high, Ultracode off), from Mon 14 Dec 2026, 12:25 Eastern. Question (`sound_design.md` section 7, card S2; B5 in section 3): the spoken lines
are silent because the EE and the IOP have different disc maps. One map for both, so that the game's own voice player finds and reads its file; no hitch when a line
starts; everything else unchanged. Patch 61, `patches/er385_voice_lines.patch`.

**Short answer: the characters speak, and every spoken line of the disc is the disc's, sample for sample.** All 472 lines of the game's table play
exactly through the disc's own driver; NEWGAME's cutscene and a conversation do so in the game, with music. A line no longer stops the game thread for about 100 ms. LuciDin, after
listening (Tue 15 Dec 2026, 11:35): **"it works now"**. Four faults stood in the way, the disc map only the first. All of it is on with the sound chip only; muted runs are as before.
No footsteps on the PS2 either (LuciDin in PCSX2), so the port's silence while walking is right.

### 78.1 What stood in the way

| # | Fault | Cure |
|---|---|---|
| 1 | **Two disc maps (B5).** The EE's search puts `VOICEALL.ADX` at sector 0x133991; the IOP's own map ends far below. The driver (`adsSetWithLsn`) asks again until the runtime stops it after 2,000,000 instructions: **about 100 ms on the game thread per line** (five times in LuciDin's listening runs of 14 Dec) | `sceCdRead` of an IOP module looks the sector up in the EE's map first (`IopHost::findDiscFile`), as the EE's own reader does; then the disc image, then the IOP's own map |
| 2 | **A sector too many at some line ends.** Where a line's length is a whole number of 32 KB halves (19 of the 472), the driver reads 17 sectors into a half of 16. In the second half that is 2 KB behind the buffer: here the stack of the streaming thread, which then never stopped the stream | Thread stacks come from the top of the memory, as on the console (read in the IOP memory of LuciDin's own PCSX2 save states of the game: `CreateThread` calls `AllocSysMemory` with type 1 and a size rounded to 256; type 1 itself works now too) |
| 3 | **The same sector in the first half** falls on the first 2 KB of the other half, which is just beginning to play. A disc delivers it when that has been handed to the chip; here it came at once: 10 ms of wrong sound 0.34 s before the line's end | Such a read takes a disc's time: 11 ms, then 2,700 sectors a second. `sceCdSync` and `sceCdDiskReady` wait or answer "busy", the callback comes at the end. The file is opened and read by a worker thread meanwhile |
| 4 | **Too little memory beside an open line.** The driver keeps the 64 KB buffer after a line has ended. The emulated heap had 832 KB: the largest music bank (0xB6310 bytes) no longer fitted, and the script command that changes the music asks again every frame for ever | The heap begins at 0xA0000 instead of 0x120000: 1.3 MB. The console has about 1.4 MB there (its last sound module ends at 0x9ECA0 in the save states) |

- **Room for the modules.** The loader refuses a module that reaches the heap. The game's nine modules end at 0x67700, 226 KB below 0xA0000, and stay there: the game loads them once, in
  its boot code; after a movie the driver is closed and started again by commands, not loaded again (nine loads in every log read, the longest 10 minutes with 13 movies). A refusal has
  always printed `[IOP] module arena exhausted`.
- **Only with the chip.** Without it (`PS2X_AUDIO` unset) nothing of this patch is active and a run is patch 59's, the stop at each line included. A first version was on in muted runs
  too, and NEWGAME stood still for 12 to 16 s at lines 2 to 5: the old sound model ends a transfer about 384 times too fast (B2), so the driver has finished a line before the game
  starts it, and its start command then tries to read a file that is not open, for ever. The clean cure for the muted stop is the chip in every run, also with the card muted (it is cheaper
  than no chip, 76.4): LuciDin's decision, with S6.
- Only sectors of files the EE has found are read this way. The game's other IOP modules read no sectors, and the EE's reader is untouched.
- The shipped driver was read in the disc's module (ER-105's listing). It needs no change: "stop" sets the state that "close" waits for.
- A line starts about 5 frames after the script asks for it: the driver does one step per frame, and the game asks once a frame.

### 78.2 Proofs

| Proof | Result |
|---|---|
| **Every line of the disc, without the game** (`voice_lines`: the disc's own LIBSD, MODMIDI, MODHSYN, SDRDRV and FSIOPSND on the emulated IOP, the game's commands, the sectors of the EE's map; the 472 entries of the game's table at 0x330940) | **472 of 472 lines: 116,622,094 stereo samples (40.5 minutes), 0 differ** from the disc's samples times the volumes. With cure 1 alone 19 lines failed |
| The same, ten other lines broken off after 0 to 59 frames before each | 472 of 472, 0 differ; the heap returns to the same state |
| NEWGAME's cutscene in the game (`proof_voice.py`: the run's capture replayed without the 48 voices) | six lines (area 71, lines 0 to 5, between 216 and 255 s): **1,082,880 stereo samples, 0 differ**, with music and effects in the same mix; three runs, the last (`ng3`) on the final patch |
| An ordinary conversation | In LuciDin's listening run (V1, 11:31): four lines of a conversation (area 90, lines 0, 1, 2 and 28): **943,616 stereo samples, 0 differ**; recording = replay, 11,995,233, 0 differ; no command above 6 ms (loading) |
| Music, effects | ER-387's five captures (`cf1`, `dv1`, `new1`, `L1`, `L2`) replay to the same hash: the chip is not touched. In `ng3` the recording equals the replay of its capture: 14,868,466 stereo samples, 0 differ; the five 2 MB pictures of the chip's memory are right |
| Movies (`proof_movie.py`) | In the same run `TEXT0.PSS` in full: 5,470,464 stereo samples, 0 differ. The opening was skipped with Start after 8.1 s: equal up to there, then the known repeat of the ring (67.7) |
| Offline tests (`ps2_iop_import_tests`) | three new: one disc map (two files of the EE's beside the IOP's own disc, long reads, the last partial sector, past the end, unknown sectors refused, one read and no new look-up per request, after a reset); a read takes time (busy, callback, a waiting thread, a wait outside a thread, a sector past the block's end, a reset in between); memory from the top. With `PS2X_VOICE_LINES=0` they fail, as they must. The other four programs pass |
| Muted NEWGAME (no chip, 300 s) | as before the patch: the six stops of 96 to 98 ms, the same refused reads and memory addresses, no standstill |
| LuciDin's ears | Listening run V1 (Tue 15 Dec 2026, 11:31 to 11:35, Hardware, sound card on, its own boot folder): **"it works now"**. Footsteps check in PCSX2 with sound, Cliff Forest (11:36 to 11:45): **"No footsteps on emulator/original"** (ER-387's open point 76.6: walking makes no sound on the PS2 either) |

### 78.3 Cost

Hardware renderer, sound chip on, the same build with and without `PS2X_VOICE_LINES=0`, on a quiet PC (Mon 14 Dec 2026, 13:52 to 14:10).

| | Before (`PS2X_VOICE_LINES=0`) | After |
|---|---|---|
| **Longest stop of the game thread when a line starts** (NEWGAME, six lines) | **96.2 to 100.2 ms each** | **0.43 ms** (the longest command of the whole scene) |
| FPS in those seconds | 53 to 54 | 60 |
| Waiting for the drive (136 reads, SSD, the file warm in Windows' cache) | - | 0.03 ms at most; the drive itself took 0.11 ms at most |
| Game thread per VBlank, NEWGAME's scene (135 s) | 9.217 ms | 9.217 ms |
| Commands (RPC), NEWGAME's scene | 5.4 ms a second | 1.0 ms a second |
| Game thread per VBlank, standing in Cliff Forest (30 s, two runs each) | 2.91, 3.03 ms | 3.09, 3.02 ms |
| Loading: the seconds below 55 FPS | 148 to 149 s and 295 to 296 s; Cliff Forest 50 to 51 s | the same seconds |

- In Cliff Forest the IOP does exactly the same work (751,972 instructions a second in both); the times differ between runs of the same kind by as much as between the two.
- **A slow drive was not tried.** The worker opens and reads the file, so the game thread waits only if the drive needs longer than the 12 to 23 ms a read takes in IOP time.
- **A muted run (no sound chip) keeps its stop of 96 to 98 ms per line**: see 78.1, "Only with the chip".

### 78.4 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_VOICE_LINES` | unset | on with the sound chip, off without it |
| | `0` | everything as patch 59 left it: no spoken lines, about 100 ms lost per line, the small heap, stacks at the bottom |
| | `1` | on without the chip as well: for the offline tests only, the game stands still with it |
| `PS2X_IOP_DISC_LOG` | `1` | a line per read of an IOP module: sector, size, the drive's time, how long the game thread waited |
| `PS2X_IOP_PROF` | `1` | now also `rpc_max_ms`, the longest single command of the second |

`PS2X_AUDIO` is as before: sound is off unless asked for, and spoken lines come with it.

### 78.5 Not verified / Unconfirmed / Unofficial

- **No comparison with a console.** The proof is against the disc's data and the driver's own commands.
- **Unconfirmed: the 11 ms before a read's first sector** (half a turn of the disc where the file lies; an estimate). With less than about 4.5 ms there, up to 10 ms of
  wrong sound would be heard near the end of some lines, and perhaps a console does that now and then. A seek from another place on the disc is not modelled.
- **The last 11 ms of 22 lines are never heard** (512 samples at most, peak 237 of 32,768): the shipped driver switches the stream off when its last block has been handed to
  the chip. The console's driver is the same code.
- One line of the disc says 44,100 Hz; the path sets no rate, so it plays 9 % fast, as the design expects of the console too.
- The IOP's own `sceCdSearchFile` still gives out its own sector numbers (below 0x100000); the game's modules never call it. Were the disc folder larger than 2 GB, the two
  ranges could meet; the EE's file is then meant.
- LuciDin's choice (Tue 15 Dec 2026): the sound chip in every run, muted at the speaker, as a card of its own (it ends the muted stop).
- Not run: a slow hard disk; the Software renderer with lines; a long session.
- **Unofficial:** the switch names, "line 71/0" (area and number in the game's table), the run tags.

### 78.6 Files

- Recomp: `patches/er385_voice_lines.patch` and its README row (61), `tools/recomp/er385_voice_lines.cpp` / `.bat` (the offline check of all lines: reads the player's disc, holds no game data), `README.md` (sound settings), `docs/sound_design.md` (status), this section.
- Patch 61 goes on top of patch 59; no generated file changes, no new file, no new library. Applied to tree 1's files (patches 1 to 60) it gives tree 2's 15 files byte for byte. A first version (SHA-1 47aa37d8) was on in muted runs too and was withdrawn before any commit.
- Outside git, `C:\rs\recomp\work_er385\`: `base\` (the files before), `scripts\` (the edits `apply*.py`, `proof_voice.py`, `q.ps1` (a run when the PC is quiet), `hw.ps1`, `run.ps1`; the
  temporary key presser `er385_keys.py`, not in the patch), `voice_tool\` (`voice_lines`), `boot\`, `boot_npc\` (boot folders with copies of saves), `cap\` and `wav\` (**disc audio**),
  `p2s\` (the memory of LuciDin's save states), `docs\ER-385_for_S5_ER-388.md` (the hand-over for the reverb).

## 79. ER-445: the wide view (16:9), first prototype (Mon 14 - Tue 15 Dec 2026)

Written by ER-445 (Opus 5.5, medium, Ultracode off), Mon 14 Dec 2026, from 13:58 Eastern. Specification:
`docs/widescreen_design.md` (ER-434), its card WS1. Patch 62, `patches/er434_wide_view.patch`.

**Short answer: with `PS2X_WIDE=16:9` the game draws a true 16:9 view: the same height, 80 degrees across instead of 64, nothing bare
at the sides, at the same frame rate; where it was already slow (looking down in the Worshipping Area) a frame takes 9 % longer.** With
nothing set the game is as before. LuciDin, after two live walks: "Looked right" (the opening cutscene) and "All looked right".

### 79.1 How it is built

| Part | File (in the tree's `ps2xRuntime/src/lib`) | What it does |
|---|---|---|
| Hooks | `er434_wide.h` / `.cpp` (new) | three small functions in front of the game's, put into the function table as free-look does |
| Shape | `er345_picture_place.h`, `er345_picture.h` / `.cpp` | one more `Shape`, `Wide` = 16:9; the wide view decides the shape, whatever `PS2X_ASPECT` says |
| Changed | `er345_settings.cpp` (the list), `ps2_runtime.cpp` (2 lines), `CMakeLists.txt` (1) | |

| Hook (design, section 4) | The game's function | What ours does |
|---|---|---|
| H1 | `func_001D7B18`, called twice at the start | x scale x 3/4, then the game's: the matrix `D_001FF100` begins with 384.0 instead of 512.0, `D_001FF140` with 15.36 instead of 20.48 |
| H2 | `func_001BF260` (an event zooms) | the game's, then the matrix's first number x 3/4. A log line names each new zoom |
| H3 | `func_0012C098` (an enemy asks whether a point is near the picture's centre) | the limit from side to side x 3/4 (80 -> 60, 300 -> 225), then the game's |

| Variable | Values | File key |
|---|---|---|
| `PS2X_WIDE` | `16:9`, `off` (as unset) | `[video] wide_view` |

Tests only, with the wide view on: `PS2X_WIDE_TEST=keys` (F5 changes between the wide view and the game's own at 4:3),
`PS2X_WIDE_TEST=<seconds>` (it changes by itself that often). Both work only while the player can walk; they put a fourth function
in front of `func_00119FE0`, and the exact matrix values come back.

### 79.2 What to know

- The hooks change numbers before or after the game's own functions; those run unchanged, and no generated file is touched.
- H3 may be interrupted by the scheduler: the limit is read before the first place where that can happen.
- Windowed with no size given, the window is still 640 x 448 and the wide picture 640 x 360 in it.
- **Still stretched in this prototype** (the design's H5 is not small): title, logos, movies, memory card screens, by a third in width.
- **Still a third too wide** until ER-446: everything 2D (HUD, text, menus).

### 79.3 Proof

| Check | Result |
|---|---|
| Offline, against the game's own generated functions (`tools/recomp/er434_wide_tests.cpp`) | 601,168 checks, 0 failed: nothing set = nothing replaced; the first matrix 384.0 / 256.0, every other number of both as shipped; zooms; F5 gives the exact old values back |
| The enemy rule in the same test | 255,626 points on a grid to twice the limits, seven depths, both limit pairs: 130 differ, all within a third of a pixel past the right limit (the game cuts to whole pixels); the same answers when the scheduler interrupts inside it |
| Picture places, settings (`er345_picture_tests.cpp`, `er345_tests.cpp`) | 174,979 and 6,939 checks, 0 failed |
| Nothing set, and `PS2X_WIDE=off`, 40 s each on a hidden desktop (Software), against the same tree without this patch | same window; stdout and stderr equal but for times, the `[fps]` lines and the two function places of the `[kbm]` line; 60.0 FPS (median) in all three |
| Wide, in the game | the log's matrix lines: 384 and 15.36 |
| GS captures at the start of the bridge (Worshipping Area), Hardware, wide and 4:3, level and 57 degrees down | **0 pixels without an opaque triangle**, in the outer 80 columns of each side and in the middle (`holes_wide.py`: ER-434's count, colours only); the picture shows posts and planks in their old shape and more cliff on both sides |
| Replays of those and of two captures of four frames | all six: end VRAM Hardware = Software |
| Live run | LuciDin, Hardware, Borderless 1920 x 1080 on the second monitor, sound on, vsync on, F5 at hand. L1 (Tue 15 Dec, 12:55-13:02): the opening cutscene, 28 changes with F5, 60 FPS; no event zoom in it. L2 (13:03-13:07): 4.5 minutes of walking, 16 changes, 60 FPS but for 16 of 272 seconds; no GPU fault, no capture taken. LuciDin: "Looked right", "All looked right" (asked about the edges, the arm, sky and water). Which places L2 reached was not said |

### 79.4 Cost

The view changed by itself every 5 s on one spot (`PS2X_WIDE_TEST=5`), automatic runs, Hardware, hidden desktop; medians of whole
seconds, those with a change in them and the one after left out.

| Spot | Seconds each | FPS, 4:3 / wide | Game CPU ms | GS thread ms |
|---|---|---|---|---|
| Worshipping Area, start of the bridge, level | 12 | 60.0 / 60.0 | 2.78 / 2.90 | 2.04 / 2.08 |
| the same, 57 degrees down | 16 | 11.6 / 10.7 (85.8 / 93.5 ms a frame, **+9 %**) | 2.70 / 2.79 | 2.01 / 2.11 |
| card 2, save 6 (a heavier view) | 21 | 60.0 / 60.0 | 8.59 / 8.73 | 4.36 / 4.35 |

GPU ms by replay (the command profile's sum, the lowest of three interleaved rounds):

| Capture | 4:3 | wide |
|---|---|---|
| level, one frame | 2.38 | 2.37 |
| 57 degrees down, four frames, per frame | 68.0 | 77.3 |

- The wide view costs about 0.1 ms of game CPU and, where the GPU is not the limit, nothing that can be seen.
- **Looking down there is slow with and without it** (spike 74.3; ER-444), and a little slower wide. For ER-444: 97 % of that time is one command
  kind, `gs_draw` (2.1 ms each), and it is **not in every frame**: 64 commands in one of the single frames and none in the other, 128 and
  136 in the two captures of four frames. So a capture of one frame can miss it.

### 79.5 What looks wrong at the sides (for ER-446 and ER-447)

Nothing was seen wrong by LuciDin in the opening cutscene and in L2. Known and as designed, for ER-446:

- HUD, text, menus: a third too wide (H4).
- Title, logos, movies, memory card screens: stretched by a third (H5).
- Screen-space sparkles fill the whole width (design 5).

For ER-447's tour: the places L2 did not reach or LuciDin did not name; an event zoom (none came: no `[wide] event zoom` line); the enemies
with behaviour 31 or 41; near walls at the far sides; cutscenes with people waiting outside the old picture.

### 79.6 Not verified / Unconfirmed / Unofficial

- **Unconfirmed**: which enemies use the rule of H3 (behaviours 31 and 41 of the table `D_00330080`; only 31 takes the 80-pixel
  question); which events zoom.
- **Not verified**: an event zoom in the game (none came in the runs); an enemy using the H3 rule live; the places of L2 by name; the game thread at the 14 to 15 ms of spike 66.5 (save 6 needed that in ER-435's runs on a busier PC and 8.6 here);
  other cards than the RTX 3050; trees 2 and 3; shapes other than 16:9.
- **Unofficial**: every name in the new files, `PS2X_WIDE`, `PS2X_WIDE_TEST`, `wide_view`, the run tags.

### 79.7 Files

- Recomp: this section, `patches/er434_wide_view.patch` and its row, `README.md` ("Picture settings"), `docs/controls.md` (F5),
  `docs/widescreen_design.md` (the state line), `tools/recomp/er434_wide_tests.cpp`, `build_er434_wide_tests.bat`,
  `er345_tests.cpp`, `er345_picture_tests.cpp`, `run_live.ps1` (clears the picture variables).
- Outside git: `C:\rs\recomp\work_er445` (`scripts\deskrun.py`, `batch1.sh`, `batch2.sh`, `rep.py`, `ab.py`, `mkhold.py`, `holes_wide.py`, `live.ps1`; `logs`, `shots`).

## 80. ER-451: the sound chip in every run, muted at the speaker (sound_design.md) (Tue 15 Dec 2026)

Written by ER-451 (Opus 5.5, medium, Ultracode off), Tue 15 Dec 2026, from 12:20 Eastern. Question (LuciDin's choice on ER-385's card, Tue 15 Dec 2026; spike 78.1,
"Only with the chip"): the sound chip and the game's own sound driver run in every run, muted ones too; muted means silent at the speaker only. Patch 63,
`patches/er451_chip_always.patch`.

**Short answer: a muted run now plays the game exactly as one with sound, and the stop at each spoken line is gone.** In a muted NEWGAME the longest IOP command
fell from 99 to 101 ms at each of the six lines to at most 0.46 ms in the whole scene; the IOP reads the lines' sectors (136 reads, 0 refused, against 8 refusals before).
Cliff Forest, muted, is 0.26 ms a frame cheaper than before and stays at 60 FPS. With sound on nothing changes: the code with sound is the same code as before. `PS2X_SPU2_MUTED=0` brings back patch 61's muted
runs, the stop included.

### 80.1 What changed

| File (tree 2) | Change |
|---|---|
| `ps2xIOP/src/emulator/core/iop_spu2.cpp` | `spu2Enabled()`: unset, the chip is on in every run. `PS2X_SPU2=1` / `0` still decides above everything; `PS2X_SPU2_MUTED=0` gives patch 61's rule (the chip only with `PS2X_AUDIO=1` or `PS2X_AUDIO_WAV`) |
| `ps2xRuntime/src/lib/ps2_runtime.cpp` | one log line at start: `[er451] sound chip on / off, speaker open / muted (no audio device)` |
| `iop_subsystem.h`, `iop_memory.h`, `Kernel/Stubs/Audio.cpp` | comments only |

Every switch that follows the chip follows it now in muted runs too: the shipped `sceSdRemote` (`Audio.cpp`), the driver's ticks and the IOP's early-out
(`iop_emulator.cpp`), the spoken lines (`voiceLinesEnabled`, patch 61), the movie callback's answer (`MPEG.cpp`) and the 50 ms catch-up (`EeScheduler.cpp`,
patch 56). `PS2X_AUDIO` itself now only opens the audio device (patch 8, unchanged); the launcher's "Sound" switch sets it, so its meaning is unchanged for players.

**Silent at the speaker: no audio device, not discarded samples.** A muted run opens no audio device, as before. The chip makes every sample; the host takes
them in `PS2AudioBackend::pushChipSamples`, which keeps nothing while no output stream runs (ER-384's code, unchanged). Chosen because it is the cheaper of the
two (no audio thread, no ring, no device) and because the game's timing cannot depend on it: the chip is clocked by the IOP's cycles, not by the sound card,
and the output ring only ever drops samples, it never waits. Opening the device and setting the volume to 0 would add an audio thread and the device's own
clock to every muted run, for nothing heard.

### 80.2 Proofs

All automatic: Hardware renderer, hidden, `PS2X_NO_PAD_INPUT=1`, no audio device in any run (Tue 15 Dec 2026, 12:24 to 12:40 and 23:31 to 23:58), in a boot folder of
the card's own (hard links to tree 2's game files, a copy of ER-385's card copy). "Before" is ER-385's exe (patch 61 and its temporary key presser), "after" this card's
(patch 63 and the same key presser). NEWGAME: 300 s, Start, Up, Cross; the six lines are area 71, lines 0 to 5, between 216 and 260 s.

| Proof | Result |
|---|---|
| **Muted NEWGAME, before** (`ng_before`) | chip off; **six stops of 99.4 to 101.5 ms** (the longest IOP command of the second, at 219, 226, 230, 237, 245 and 255 s); 8 reads refused, none made |
| **Muted NEWGAME, after** (`ng_after`) | `[er451] sound chip on, speaker muted (no audio device)`; **no command above 0.46 ms between 200 and 270 s** (8.79 ms once, at 9 s, while booting); 136 reads, 0 refused; the lines start at 216, 222, 226, 233, 242 and 251 s (IOP time) |
| **The switch back** (`ng_back`: after, with `PS2X_SPU2_MUTED=0`) | chip off, the HLE `sceSdRemote`; six stops of 100.2 to 104.2 ms; 8 refused: as before |
| Frames in the scene (200 to 270 s, 4,196 VBlanks) | before 4,129, after 4,139, back 4,141. The seconds below 57 frames left in all three runs fall where the GS's time jumps (130 to 400 ms a second at the scene's cuts) while no IOP command is long; not looked into |
| IOP tests (the chip on by default now) | 5 of 5 programs; `ps2_iop_spu2_tests` 20 of 20 |
| **Every voice line of the disc** (`tools/recomp/er385_voice_lines`, built against this tree) | **472 of 472 equal, 116,622,094 stereo samples, 0 differ**; with ten other lines broken off before each: the same |
| A run with sound, recorded (`ng_snd`: `PS2X_AUDIO_WAV`, `PS2X_SPU2_CAPTURE`, `PS2X_SPU2_LOG`) | the recording equals the replay of its capture: 14,530,530 stereo samples, 0 differ; the five 2 MB pictures of the chip's memory are right |
| NEWGAME's lines in it (ER-385's `proof_voice.py`) | **six lines, 1,082,880 stereo samples, 0 differ**, the same count as ER-385's `ng3` |
| Movie sound (`proof_movie.py`) | `TEXT0.PSS` in full: **5,470,464 stereo samples, 0 differ**; the opening skipped with Start after 8.1 s: equal up to there, then the known repeat of the ring (67.7) |
| The clean exe (no key presser), 40 s hidden | `[er451] sound chip on, speaker muted (no audio device)`, the shipped `sceSdRemote`; title screen at 60 FPS; no error line (Tue 15 Dec 2026, 23:59 to 00:00) |

- **Music, effects and voices with sound on are unchanged by construction**: with `PS2X_AUDIO=1` the chip was on before too, and every line that runs with it is
  unchanged (`spu2Enabled()` gives the same answer; only the log line is new). The recorded run above is that path without an audio device.
- `ng_snd`'s frame rate is not a measure: the capture and the register log cost the game thread time (its longest command, 33.5 ms, is writing them).

### 80.3 Cost

Muted, standing in Cliff Forest after loading slot 1 (60 to 95 s of each run), two rounds, `cost2.py`. Beside Discord, Stream Deck and a web view (0.5 of a core in all,
the same in all four runs); Tue 15 Dec 2026, 23:50 to 23:58.

| Muted, Hardware renderer | before (no chip) | after (chip) |
|---|---|---|
| **Game thread per VBlank** | 3.489, 3.489 ms | **3.233, 3.217 ms** |
| IOP per frame | 0.782, 0.789 ms | 0.493, 0.537 ms |
| IOP instructions a second | 13,800 (the driver never ticks) | 795,062, 795,068 (the game's own driver) |
| Slices skipped by the early-out | 0 % | 97.3 % |
| FPS, 60 to 100 s | 60 in every second (lowest 59.8, 59.9) | 60 in every second (lowest 59.8, 59.9) |

- **The chip makes a muted run 0.26 ms a frame cheaper**, as ER-387 measured with sound (76.4): the IOP's early-out comes with the chip and saves more than the chip and
  the driver cost. 60 FPS places stay at 60.

### 80.4 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_SPU2_MUTED` | unset or `1` | the sound chip in every run (new) |
| | `0` | patch 61's rule: muted runs without the chip (the original sound model, the stop of about 100 ms at each spoken line) |
| `PS2X_SPU2` | `1` / `0` | as before: the chip on / off whatever else is set |
| `PS2X_AUDIO` | `1` | the sound card (the speaker); unset or `0`: muted, with the chip |

### 80.5 Not verified / Unconfirmed / Unofficial

- Not run: the Software renderer muted with the chip; a long session; tree 1 and tree 3 (the patch is not in them yet).
- No listening run: the sound path is the same code as patch 61's, and the recording of a run proves the chip's output, not the speaker's.
- **Unofficial:** the switch name `PS2X_SPU2_MUTED`, the run tags.

### 80.6 Files

- Recomp: `patches/er451_chip_always.patch` and its README row (63), `README.md` (sound settings), `docs/sound_design.md` (status), this section.
- Patch 63 goes on top of patch 61: its `iop_memory.h` hunk is in a comment of patch 61, so trees 1 and 3 need patch 61 first (the other four files apply there; `ps2_runtime.cpp` 4 lines lower with fuzz 1 in tree 1). No generated file changes, no new file, no new library. Clean exe of tree 2: SHA-1 3324c6b1.
- Outside git, `C:\rs\recomp\work_er451\`: `base\` (the files before), `scripts\` (`apply.py` (the edit), `runs.ps1`, `stops.py`, the run scripts after ER-385's;
  the temporary key presser `er385_keys.py`, not in the patch), `exe_before\` (ER-385's exe with the key presser), `cap\` and `wav\` (**disc audio**), `logs\`.

## 81. ER-388: sound S5, the reverb (sound_design.md) (Wed 16 Dec 2026)

Written by ER-388 (Opus 5.5, high, Ultracode off), Wed 16 Dec 2026, from 02:05 Eastern, while LuciDin slept (automatic runs only). Question (`sound_design.md`
section 7, card S5): the chip's reverb on both cores, volume sweeps, the SPU2 interrupt if the game relies on it, noise and pitch modulation only if the game
uses them; speech stays dry; a switch back. Patch 64, `patches/er388_sound_s5.patch`.

**Short answer: music and effects now go through the chip's reverb, as the game sets it; speech stays dry, sample for sample.** The game uses one reverb in
every place: mode 4, which is the public notes' "Studio Large" preset, on core 1, returned at 0x2700 (about 30 %). It uses no other part of S5 except one
volume sweep that cannot be heard. All 472 spoken lines of the disc, NEWGAME's six lines and the story movie are still the disc's, sample for sample, with the reverb running;
three new captures (Cliff Forest, NEWGAME, the save room by Waterfall Cavern) replay identically twice and equal their runs' recordings. The reverb sits about 6 dB below the
dry sound and costs about 0.05 ms a frame; 60 FPS places stay at 60. LuciDin's A / B against PCSX2 (Thu 31 Dec 2026): **"R sounds like PCSX2"**. `PS2X_SPU2_REVERB=0` brings back patch 63's dry sound exactly (11 old captures: the same hashes).

### 81.1 What the game asks of the chip (read in the game first)

| What | Where it was read | Finding |
|---|---|---|
| The reverb's setting | `func_00163FC8` (the driver's start), Decomp `src/text_00150878.c` | `func_001CDEA0(4, 0x2700, 0x2700, 0x28, 0x28, 0x2700, 0x2700)`, then `func_001CDFD0`: command 0x40070 sends that 24-byte record (mode 4 with 0x100, depth 0x2700 both sides, delay and feedback 0x28). It is the only caller of either; nothing else in the game changes the reverb |
| What the driver writes | 11 captures (`cf1`, `dv1`, `L1`, `L2`, `new1`, `ng1` to `ng3`, `npc1`, `V1`, `ng_snd`: about 45 minutes, Cliff Forest, Disposal Valley, the areas around them, NEWGAME, a conversation) | at every start of the driver: core 1's 22 addresses and 10 volumes, the work area 0xFC810 to 0xFFFFF (0x37F0 words), effect volume 0x2700 both sides, attribute 0xC081 (reverb writes on); **one value per register in all 11** |
| Which preset | psx-spx's "Reverb Examples" | the 32 values are "Studio Large" exactly, the addresses times four (16-bit words instead of 8-byte units): the register order of the SPU2 is the PS1's, read here from the game |
| Core 0 | the same captures | its reverb never writes (attribute 0xC000), effect volume 0, work area 8 words at 0xEFFF8: silent |
| The wet gates | the same | core 0's mixer 0x0FF0, core 1's 0x0FCF: voices dry and wet on both cores, core 0's output wet into core 1's reverb, **the PCM input of core 1 (spoken lines) dry only** (bits 5 / 4 clear); the voices' wet gates 0x18C / 0x194 follow their dry gates |
| Volume sweeps | the same | **one**: both main volumes get 0xFFFF (exponential decrease at the slowest rate, one step in 2^20 samples) for about 1 ms before each close of the driver, then 0. No voice sweep, no effect-volume sweep |
| The SPU2 interrupt | the same | never: the interrupt address (0x19C / 0x19E) is never written, attribute bit 6 never set |
| Noise, pitch modulation | the same | only ever written as 0 (as spike 70.4 said) |

So S5 here is the reverb, plus the main volume sweep for exactness. Not modelled, because the game never asks for them: voice sweeps, noise, pitch modulation,
the interrupt; each still says so once in the log if it is ever asked for.

### 81.2 The reverb (new `ps2xIOP/src/emulator/core/iop_spu2_reverb.h` / `.cpp`)

| Part | What |
|---|---|
| Formula | psx-spx's "SPU Reverb Formula", side by side: input times vLIN / vRIN; same-side and different-side reflections (vIIR, vWALL) written into the work area; four combs; two all-pass filters, each written back; the result times the core's effect volume |
| Addresses | 16-bit words, relative to the current address, wrapped round in the work area (start 0x2E0 / 0x2E2, end 0x33C with 0xFFFF below it). A write to the start sets the current address to it |
| Rate | half the sample rate: the left side at even samples, the right at odd ones (psx-spx: one cycle each); the current address moves on after the right one; each side's result is held until its next step |
| Writes | only with the core's attribute bit 7; without it nothing is written and the reads go on (psx-spx's "Reverb Disable") |
| Volumes | the ten reverb volumes and the effect volume are plain signed fractions of 0x8000 (psx-spx: "All volume registers are signed 16bit"); products round down; what is written is limited to 16 bits |
| The wet mix | voices through 0x18C / 0x194 and mixer bits 9 / 8; the PCM input through bits 5 / 4; core 0's output into core 1 through bits 1 / 0 |
| The core's sum | dry voices + PCM + core 0 (core 1 only) + reverb times effect volume, one 16-bit limit, then the main volume (as before) |
| Main volume sweep (`Spu2Sweep`) | psx-spx's sweep: linear or exponential, up or down, shift and step as the envelope's; it starts at the current level. The pieces the chip renders end where a sweep steps, so every piece keeps fixed volumes |

- **Our own code from the public notes only**: Martin Korth's psx-spx and ps2tek, the copies ER-387 saved on 13 Dec 2026 (`work_er387\refs`; nocash's site has no robots file and
  no terms against it). The SPU2's register places were not taken from a document: the game's own driver writes them (81.1). No emulator's source was read.
- **The mix runs sample by sample when the reverb is on**; with it off (`PS2X_SPU2_REVERB=0`) the old loop runs, unchanged. The reverb runs on when nothing is heard: its tail,
  and its address must move on.
- **Speech stays dry by the game's own mixer**: core 1's PCM input (bits 5 / 4) is never wet in this game, and the voices' wet sum never includes it.
- The replay (`ps2_iop_spu2_replay`) now also counts the words of a memory picture that differ outside both reverb work areas.
- `tools/recomp/er385_voice_lines.cpp` now starts the driver with the game's reverb (command 0x40070 and the record of `func_001CDFD0`), so its 472 lines are checked
  with the reverb running; `ER385_NO_EFFECT=1` gives ER-385's start.

### 81.3 Proofs

| Proof | Result |
|---|---|
| Known-answer tests (`ps2_iop_spu2_tests`) | **26 of 26**. New, six: **one impulse into the game's preset worked out by hand** (the first writes -14256 = -0x4000 * vIIR, the next -1852; nothing heard for 948 steps (39.5 ms), the shortest way through the different-side write and the third comb; then -3362 on the left, the right still silent); **against a second model** written from the notes as they stand (byte addresses, the sides by name, the wrap by hand): 120,000 samples each with writes on and off, and two small areas with random addresses and volumes (the wrap, the limits, vIIR = -0x8000): every sample and the whole memory equal; **the chip against the unit** with the game's registers written as the driver writes them (a voice wet only): 30,000 stereo samples and the work area equal; **spoken lines stay dry** (the game's mixer: output equal to the chip without reverb, the work area never touched; with bit 5 set it is); **writes off** (nothing written, with vAPF2 = 0 the output is the delayed sample, as psx-spx says); **volume sweeps** (the game's 0xFFFF: no change for 2^20 samples, then -5; linear and exponential, both ways, negative phase; in the chip sample by sample; the game's 48 samples sound as no sweep). "Slices do not matter" now runs again with both reverbs on. With `PS2X_SPU2_REVERB=0` the chip test fails, with `PS2X_SPU2_SWEEPS=0` the sweep test, as they must |
| **Every voice line of the disc, with the game's reverb running** (`er385_voice_lines`, now with command 0x40070) | **472 of 472 equal, 116,622,094 stereo samples, 0 differ**, nothing after any line's end; with ten other lines broken off before each: the same. The driver sets the reverb as in the game (effect volume 0x2700, attribute 0xC081) |
| The 11 captures of ER-387, ER-385 and ER-451, with both switches off | **11 of 11 the hashes of patch 63's replay** |
| The same, main volume sweeps on | 11 of 11 the same hashes: the game's sweep cannot be heard |
| The same with the reverb | each replays to the same hash twice; their memory pictures now differ **inside the work area only** (0 words outside), as expected of captures made without the reverb |
| New capture, Cliff Forest (`cf_cap`, 120 s, menu beep, sword, magic) | replays to the same hash twice (9abc38ec); **the replay equals the run's own recording: 5,773,016 stereo samples, 0 differ**; its 4 memory pictures equal |
| How loud the reverb is (`cf_cap` against its replay without reverb) | 6.2 dB below the dry sound over 120 s (5.7 to 7.5 dB per 10 s of play); the movie before the title gets none; samples at the final limit 559 instead of 284 (of 11.5 million) |
| New capture, NEWGAME (`ng_cap`, 300 s: the movies, the story, the boat scene, six spoken lines) | replays to the same hash twice (659c6e22); **the replay equals the recording: 14,384,904 stereo samples, 0 differ**; its 5 memory pictures equal |
| **NEWGAME's spoken lines, with music, effects and the reverb in the same mix** (ER-385's `proof_voice.py`) | **six lines (area 71, lines 0 to 5), 1,082,880 stereo samples, 0 differ**: the same count as ER-385's `ng3` and ER-451's `ng_snd` |
| **Movie sound** (`proof_movie.py`, the same run) | `TEXT0.PSS` in full: **5,470,464 stereo samples, 0 differ**; the Agetec logo silent as before; the opening skipped with Start after 8.1 s: equal up to there, then the known repeat of the ring (67.7), as in ER-451's run |
| New capture by Waterfall Cavern (`wc_cap`, 132 s, Software renderer, `p.ps2` save 2: Lv 59). **The automatic run reached the save room next to the cavern, not the cavern itself** (it walked into the room's wall; screenshots); the game's reverb is the same in every place (81.1), and this capture shows the same registers again | replays to the same hash twice (6d40eddd); **the replay equals the recording: 6,352,825 stereo samples, 0 differ**; 4 memory pictures equal; the reverb 6.3 dB below the dry sound; at the final limit 19 values instead of 16 |
| **LuciDin's ears: A / B against PCSX2** (Thu 31 Dec 2026, 12:35 to 13:18, sound on, LuciDin drove) | three runs: P = PCSX2 (from the opening to a cave: PCSX2's memory cards did not load), R = the port with the reverb (tree 2, exe b6a98da9; `p.ps2` save 2, Waterfall Cavern), D = the same exe with `PS2X_SPU2_REVERB=0`. His verdict: **"R sounds like PCSX2"**; the tails are not grainy. In R the driver set the reverb as in the game (effect volume 0x2700, attribute 0xC081). A slowdown of about 5 s in the save menu fell during another card's runs |

### 81.4 Cost

Muted, Hardware renderer, standing after loading (Cliff Forest from the card copy's slot 1, 60 to 95 s; Disposal Valley from `p.ps2`, 70 to 110 s), two rounds, `cost2.py`;
Wed 16 Dec 2026, 02:46 to 03:15, alternating with ER-446's Software runs (never at the same time: the slot file). "Before" is this card's exe with `PS2X_SPU2_REVERB=0` and
`PS2X_SPU2_SWEEPS=0` (patch 63's sound).

| Muted, Hardware renderer | before | after (reverb) |
|---|---|---|
| **Cliff Forest, game thread per VBlank** | 2.905, 2.922 ms | **2.955, 2.955 ms** |
| Cliff Forest, IOP per frame | 0.401, 0.418 ms | 0.542, 0.558 ms |
| **Disposal Valley, game thread per VBlank** | 7.312, 7.295 ms | **7.356, 7.383 ms** |
| Disposal Valley, IOP per frame | 0.453, 0.473 ms | 0.557, 0.498 ms |
| The chip's own work, per second of sound | 5.5 (CF), 4.9 to 5.0 ms (DV) | 8.5 to 8.6 (CF), 8.0 ms (DV) |
| FPS, every second of the window | 60 (lowest 59.7 to 59.9) | 60 (lowest 59.7 to 59.9) |

- **The reverb costs about 3 ms per second of sound, 0.05 ms a frame; the game thread 0.03 to 0.09 ms per VBlank.** 60 FPS places stay at 60. The IOP's instructions are the
  same to the unit (795,176 and 623,249 a second): the driver does exactly the same work.
- The replays agree: 3.5 to 3.6 ms of work per second of sound without the reverb, 6.3 to 6.5 ms with it (`cf_cap`, `ng_cap`).

### 81.5 Switches

| Variable | Value | Effect |
|---|---|---|
| `PS2X_SPU2_REVERB` | unset or `1` | the reverb on both cores (new) |
| | `0` | everything dry, as patch 63 left it |
| `PS2X_SPU2_SWEEPS` | unset or `1` | main volume sweeps (new; the game's own is silent) |
| | `0` | a sweep keeps the volume, as patch 63 left it |
| `PS2X_SPU2_VOICES` | `0` | as before (the chip as S3 left it): no voices, and now no reverb and no sweeps either, so ER-385's `proof_voice.py` replay is unchanged |

### 81.6 Not verified / Unconfirmed / Unofficial

- **LuciDin's A / B against PCSX2 (Thu 31 Dec 2026): "R sounds like PCSX2".** No comparison with a console; besides his ears the proofs are our own
  arithmetic against the public notes.
- **Unconfirmed: the resampling.** psx-spx describes the reverb at half rate, one side per sample, and nothing between: here the input is taken as it
  is at that sample and the result held for two. The real chip may filter both ways; LuciDin heard no grain in the A / B, so it stays as the notes say.
- **Unconfirmed (the notes leave it open):** that the sums before vIIR are kept whole and only what is written is limited; that an all-pass filter goes on with
  the limited value; rounding down of every product; that the reverb's result joins the core's sum before the main volume, under one limit; that a write
  to the start of the work area restarts the current address on the SPU2 (psx-spx says so of the PS1's); that an end below the start silences it;
  which sample is left and which right (the left at even samples since the IOP's reset); that the core's mute (attribute bit 14) closes the wet gates too;
  that the effect volume is a plain fraction (psx-spx: all reverb volumes are; the main and voice volumes are 15 bits, doubled).
- **Sweeps:** the phase bit of a negative sweep, and the sign kept by an exponential decrease, are psx-spx's guesses as well; the game's only sweep does not
  depend on them.
- LuciDin noticed in PCSX2 that the attacks have the cave's reverb outdoors too (beach, village): the game sets one reverb everywhere (81.1), and the port
  does the same. A reverb per area (ER-454, new behaviour, his ruling per area) and an in-game debug menu (ER-455) are future cards.
- Not modelled because the game never asks for them (spike 81.1): voice volume sweeps, noise, pitch modulation, the SPU2 interrupt. Each says so once in the log.
- Not run: the Software renderer for cost, a long session, tree 1 and tree 3 (the patch is not in them yet).
- **Unofficial:** the switch names, "wet", "dry", the run tags, "Studio Large" as the name of mode 4 (it is psx-spx's name for the preset the values match).

### 81.7 Files

- Recomp: `patches/er388_sound_s5.patch` and its README row (64), `tools/recomp/er385_voice_lines.cpp` (the game's reverb at the driver's start),
  `README.md` (sound settings), `docs/sound_design.md` (status), this section.
- Patch 64 goes on top of patch 63 (made on tree 2: patches 1-53, 56, 59, 61, 63; it applies to trees 1 and 3 in a dry run). `ps2xIOP` only: new
  `iop_spu2_reverb.h` / `.cpp`; `iop_spu2.h` / `.cpp`, `CMakeLists.txt` (CMake runs again for the new file), `tests/iop_spu2_tests.cpp`,
  `tests/iop_spu2_replay.cpp`. No generated file changes, no new library. Clean exe of tree 2: SHA-1 b6a98da9 (45 s hidden: both log lines, title screen at 60 FPS, no error line).
- Outside git, `C:\rs\recomp\work_er388\`: `base\` (the files before), `scripts\` (`regs.py`, `timeline.py`, `survey.py` (what the driver writes),
  `replays.ps1`, `wetdry.py`, `run.ps1` / `runs.ps1` (the automatic runs), `make_patch64.sh`; copies of ER-451's `proof_voice.py`, `proof_movie.py`,
  `cost2.py`, `watchdog.ps1`, `gpu_busy.ps1`; the temporary key presser `keys.py`, not in the patch), `cap\` and `wav\` (**disc audio**), `shots\`,
  `logs\`, `docs\` (`ab_for_lucidin.md`: the morning's A / B).

## 82. ER-446: the 2D in the wide view (Wed 16 Dec 2026)

Written by ER-446 (Opus 5.5, medium, Ultracode off), Wed 16 Dec 2026, from 02:05 Eastern (a night card: automatic runs only).
Specification: `docs/widescreen_design.md` (ER-434), its card WS2, hooks H4 and H5, with LuciDin's answers of Tue 15 Dec 2026
(section 9: the HUD at the edges and corners by default, the 4:3 middle as an opt-out; title, logos and movies 4:3 with black sides).
Patch 65, `patches/er446_wide_2d.patch`.

**Short answer: with `PS2X_WIDE=16:9` the HUD, text and menus are drawn at their own shape again; the HUD sits at the picture's
edges (or, with `PS2X_WIDE_HUD=middle`, in the 4:3 middle with everything else); the title, the logos, the loading screens, the
menus from the title and the movies are shown at 4:3 with black sides.** With nothing set the game is as before. LuciDin has not seen it yet (a night card: his tour is ER-447).

### 82.1 How it is built

All in `er434_wide.h` / `.cpp` (patch 62's files), one line in `er345_picture.cpp` (the presenter), one in `er345_settings.cpp` (the list).

| Hook | The game's function | What ours does |
|---|---|---|
| H4 | `func_00178700` (a sprite: 2 corners), `func_0017B000` (a quad: 4), `func_0017B380` (a quad with four colours: 4), `func_0017ADC0` (a box in whole pixels) | x' = a + (x - a) x 3/4 for every corner, a = the picture's left edge, centre or right edge; then the game's function. Corners in memory are handed over as a narrowed copy, the caller's own are never written; the box's edges are narrowed in its registers |
| H5 | `func_00101F20` (the title, with its two movies), `func_00101A58` with 2 (the menu from the title), `func_00103160` and `func_001032D8` (loading), `func_001C4FF0` (a movie) | from here on the picture is 4:3 and H4 does nothing |
| | `func_00117630` (the world is drawn, every frame) | from here on 16:9 again |

Which anchor: what the call comes back to (the generated function table holds every return address, 263 of them for these
functions, all checked). The HUD (`func_00178C60`) is the left edge (compass, bars, numbers at the top left); the rings it draws
(`func_0017A300`) the right edge; everything else the middle. The HUD's text goes through `func_00177858`, which the two text
functions reach by a jump (their caller's return address stays): there the caller is read from that function's frame
(sp + 0xF0, the only place it keeps it). A draw over the whole picture (a fill, a dimmer: from x <= 0 to x >= 639) is left as it is.

Why no state after the call: the EE scheduler can stop the game's function at any call or loop and go on with it later without
ours (the runtime unwinds and enters the function in the middle). So H4 never puts anything back after the call; the copies
sit in a ring of 256 x 64 bytes from the runtime's own guest heap (taken at the first narrowed draw), and H5 only sets a flag
where a screen begins.

| Variable | Values | File key |
|---|---|---|
| `PS2X_WIDE_HUD` | `edges` (default), `middle`; only with `PS2X_WIDE=16:9` | `[video] wide_hud` |

The corner places of the HUD are ours (Unofficial): each part keeps the distance from its edge that it has on a 4:3 TV.

### 82.2 What to know

- `[wide]` log lines (stdout): the 2D's start line, the copies' address, and each change between 4:3 and 16:9 with the number of
  draws narrowed so far (left, middle, right, over the whole width, not narrowed).
- The presenter shows a frame a field or two after the game drew it, so a change of shape may show one frame in the old shape;
  the changes come on black screens. Seen in the automatic runs: none of the pictures caught a frame in the wrong shape.
- Not changed: fades, flashes, cutscene bars, the under-water wobble (their own functions over the whole width); the screen-space
  sparkles (still the whole width, design 5); the in-game menu's background (the last game picture, wide).
- The mouse in menus (ER-439, not built) must undo H4's narrowing for the pointer's x.

### 82.3 Proof

| Check | Result |
|---|---|
| Offline, against the game's own generated 2D functions (`tools/recomp/er446_wide_2d_tests.cpp`) | 41,205 checks, 0 failed: 11,437 draws (sprites, quads, quads of four colours, boxes; a grid of corners at every 1/16 pixel round the edges and the centre, and past both sides) through the hooks give the same packet bytes at `func_00104478` as the game's own function given corners narrowed by the design's formula, computed apart in doubles; the caller's memory unchanged after each; the same with the scheduler stopping the functions midway (thousands of pauses, the rest run without the hook); text through `func_00177730`, `func_001777F0`, `func_00177858` anchored as their caller; the six H5 places; nothing set and a 4:3 screen: the game's own packets, no memory taken |
| ER-445's test with the new code (`er434_wide_tests.cpp`, two stand-ins added) | 601,168 checks, 0 failed |
| Settings, picture (`er345_tests.cpp`, `er345_picture_tests.cpp`) | 6,949 (two new: `wide_hud`) and 174,979 checks, 0 failed |
| Nothing set | GS captures of frame 240 (Software, hidden): the exe before (c79cdce1) twice, the new one (80ee5a7d) with nothing set and with `PS2X_WIDE=off`: the same 8,399,198 bytes but for the capture's own `time=` line (2 to 4 bytes). (Frame 780 is not the same frame from run to run: the old exe against itself differed there by 154,031 bytes; the new exe unset against off: 3, the time.) Nothing set: no `[wide]` line |
| Pictures (automatic runs, Software, hidden desktop, window 1280 x 720) | `C:\rs\recomp\work_er446\shots`, 51 pictures from 8 runs, a test exe with two test-only additions (`diag446.py`: ER-451's pad key presser, several pictures per run). Title: 4:3 with black sides in the wide view. Menus from the title (Load Data, Load?): 4:3. The intro text movie (TEXT0): 4:3 (its text 830 pixels wide against 892 in the shipped square view: 960 against 1,028, the two boxes). HUD in the Cliff Forest save room: at the top left edge, its round parts round again (`edges`); with `middle` the same size and place as in the 4:3 picture. In-game menu, Save Data and the "Overwrite?" box: in the 4:3 middle at their own shape, the game picture wide behind them. The opening scene (in-engine, wide): its bars over the whole width; none of the four pictures caught a line of text |

### 82.4 Not verified / Unconfirmed / Unofficial

- **Not verified**: LuciDin's look at it (ER-447's tour); the rings at the top right (none showed in the save used; anchored right offline only); a dialogue line in a conversation with a person (the opening scene's pictures caught none; the save room's boxes go the same way); the shop, the ring screen, the memory card screens in the game beyond Save Data; the ending's movies; Hardware renderer (the runs were Software; the hooks only change numbers the game hands to its own functions); trees 2 and 3; shapes other than 16:9; cost (the hooks run a few hundred times a frame; not measured)
- **Unconfirmed**: what each hooked function is for (readings of the decomp); that no other 2D path is drawn by its own packets
  (14 functions of the two main files are still assembly).
- **Unofficial**: the HUD's edge places, `PS2X_WIDE_HUD`, `wide_hud`, every name in the new code.

### 82.5 Files

- Recomp: this section, `patches/er446_wide_2d.patch` and its row, `README.md` (`PS2X_WIDE`, `PS2X_WIDE_HUD`),
  `docs/widescreen_design.md` (the state line), `tools/recomp/er446_wide_2d_tests.cpp`, `build_er446_wide_2d_tests.bat`,
  `er434_wide_tests.cpp`, `er345_tests.cpp`.
- Outside git: `C:\rs\recomp\work_er446` (`scripts\runs.sh`, `builds.sh`, `diag446.py` (test only), `deskrun.py`; `logs`, `shots`).

## 83. ER-444: looking down in the Worshipping Area (Thu 31 Dec 2026)

Written by ER-444 (Opus 5.6, high, Ultracode off), Thu 31 Dec 2026, from 11:10 Eastern. The slowness is spike 74.3's and 79.4's.
Patch 66, `patches/er444_own_texture_page.patch`.

**Short answer: every second frame about 19 triangles of a flat black mesh went through the renderer's one-thread path, because
their texture lies in the page they draw into. They now run in parallel, bit for bit the same: 57 degrees down costs
2.6 ms of GPU time a frame instead of 68.6, and the game holds 60 FPS there (12 before) and at every angle down to 75.**

### 83.1 The cause

| Question | Answer (CPU dry runs of the captures, `PS2X_GS_HW_PASSLOG=1`) |
|---|---|
| Which primitives | triangles of one strip mesh, vertex colour 0, 0, 0, 88 a frame; it lies where the chasm under the bridge is (Unconfirmed that it is the chasm) |
| Which test refuses them | "a texture page is among the pages the primitive writes" (feedback), all 106 of 106 refusals in four captures |
| Why | texturing is on and `TEX0` is 0: a 1 x 1 texture at address 0, which is the first pixel of frame buffer 0. A triangle that reaches the top left 64 x 32 pixels of that buffer shares its 8 KiB page |
| Why not in every frame | the game draws into page 0 and page 70 in turn; only the first holds address 0 |
| Why it depends on the direction | the mesh must reach that corner of the picture (spike 74.3: 0.3 radians further left cost 19 ms) |

| Capture | Triangles refused | Box pixels | `gs_draw` dispatches of 256 pixels |
|---|---|---|---|
| `down43` (1 frame) | 19 | 13,259 | 64 |
| `er435_down57` (1) | 19 | 13,138 | 65 |
| `down43x4` (4) | 38 | 26,518 | 128 |
| `down169x4` (4) | 30 | 29,934 | 136 |
| `down169`, `level43` (1 each) | 0 | | 0 |

One dispatch is one GPU thread in soft float: 2.1 to 2.2 ms. 64 of them are 134 ms in every second frame.

### 83.2 The change (patch 66)

Software reads textures through a copy of one 8 KiB page (`TexturePageCache`): a read of another page copies that page first, a read of
the same page returns the copy, whatever was written since. If a primitive's **whole texture set is one page**, it misses at most once, at
its first read; each pixel reads its texels before it writes. So every read of the primitive returns one copy that is older than
anything it writes: the one already held (stale or not), or the page as the primitive found it. Its pixels cannot influence each
other.

- `recordDraw`: such a primitive, if the other rules of the parallel path hold, no longer goes to `gs_draw`. Two pages or more: as before.
- `gs_draw_aux.comp` mode 2 puts that copy behind local memory (the buffer is 8 KiB larger), `gs_draw_par.comp` reads it there, mode 3
  leaves it in the record if a pixel read a texel.
- `PS2X_GS_HW_OWNPAGE=ordered` (Unofficial): the old path. Log lines `[er444]`.
- **A trap:** the first version chose between memory and copy with an `if` in the texel load. The driver copies it into every texture
  format's path: the first start took 14 minutes (857 s, a build beside it). Now only the index is changed: 293 s for the module against 295 s for the
  old one, timed side by side as modules the driver had not seen. No other module's SPIR-V changed.

### 83.3 Proof

| Check | Result |
|---|---|
| Replays of all 53 captures, Hardware against Software (end memory, presented frames, latches) | **212 of 212 equal**: GS thread 0 / 1 / check, and the old path; check mode 0 mismatches. With the patch no primitive of any capture takes the one-thread path |
| Software rows against ER-420's | 138 of 138 the same |
| Fuzzer, new `--ownpage` (half of the textures inside a page the primitive may write; seeds 4441-4445) | 30,000 steps, **0 differences; 2,419 primitives on the new path**: 605 found the copy an earlier primitive had taken, 286 of those stale; 984 paletted; 158 with the page in the Z buffer. 40 % of its CLUT loads read from such a page |
| The same with `PS2X_GS_HW_OWNPAGE=ordered` (seed 4446) | 3,000 steps, 0 differences |
| Fuzzer, ER-420's campaign with new seeds (4451-4454, 4456-4460) | 9 of 9 jobs, 79,000 steps, **0 differences** (38 primitives on the new path: these states rarely make one) |
| Start-up self-test | eight more primitives (record elsewhere, held and stale, a triangle that covers no pixel, two pages); equal |

| Planted error | Self-test | Fuzzer |
|---|---|---|
| P1 the copy is always taken from memory (a stale one is lost) | refuses | caught, step 146 |
| P2 the record is not set afterwards | refuses | caught, step 7 |
| P3 the record is filled from memory after the draw | refuses | caught, step 7 |
| P4 the pixels read live memory (real feedback) | refuses | caught, steps 156 and 105 |
| P5 the record is set although no pixel read | refuses | caught, step 1,348 |

An earlier `--ownpage` (1,149 primitives, 0 differences) did **not** catch P4: its random tests, masks and colours hid nearly every
texel. It was made to show them (70 % of its cases: every pixel passes, the drawn area covers the texture); the numbers above are the
final version's.

### 83.4 Speed

GPU ms of a whole capture (the command profile's sum, three interleaved rounds, minima, the same end memory):

| Capture | Before | After |
|---|---|---|
| `down43x4`, 57 degrees down, 4 frames | 274.2 (68.6 a frame) | 10.5 (2.6) |
| `down169x4`, the same in the wide view | 310.3 (77.6) | 10.3 (2.6) |
| `down43` / `er435_down57`, one slow frame | 135.3 / 134.1 | 4.0 / 4.0 |
| `down169`, `level43`, `level169` (no such triangle) | 2.26 / 2.39 / 2.38 | 2.28 / 2.39 / 2.40 |
| ER-348's Worshipping Area, ER-141 corridor, ER-280 | 7.98 / 3.68 / 6.76 | 7.97 / 3.68 / 6.79 |

In the game (automatic, hidden, Hardware, the same test exe twice; ER-435's sweep from the start of the bridge with `PS2X_LOOK_LIMIT=75`; ms a
frame by angle below level):

| Path | Direction | level | 30 | 45 | **57 (as shipped)** | 61 | 65 | 69 | 73 | 75 |
|---|---|---|---|---|---|---|---|---|---|---|
| `ordered` (before), 12:07 | yaw -1.6 | 17 | 17 | 49 | **89** | 86 | 143 | 98 | 191 | 167 |
| | yaw 0.0 | 17 | 17 | 17 | **78** | 204 | 158 | 104 | 225 | 193 |
| patch 66, 12:26 | yaw -1.6, 0.0 and every other the sweep reached | 17 | 17 | 17 | **17** | 17 | 17 | 17 | 17 | 17 |

60.0 FPS (median of 110 seconds, the `[fps]` lines); the only two seconds below 58 are the save loading, the same in both runs. LuciDin's
saves in `boot`, `boot2`, `boot3` are unchanged by hash.

**LuciDin's look** (Thu 31 Dec 2026, 21:04 to 21:11; tree 3, Hardware, sound on, 960 x 720, mouse look, `PS2X_LOOK_LIMIT=75`), asked about looking
straight down from the bridge: **"everything looks smooth"**. The `[fps]` log of the 415 seconds: median 59.9; apart from start and loading (to 120 s)
13 seconds at 46 to 57 FPS, all between 130 and 160 s. There the game thread took 13 to 15 ms a frame and the GS thread about 11, against 1 to 2 ms
and about 3 later in the run: the processor's side, which patch 66 does not touch. Where LuciDin stood then is not recorded.

### 83.5 Not verified / Unconfirmed / Unofficial

- **Not verified**: what made those 13 seconds slow; other places that draw with `TEX0` = 0 or into their own texture page (none in the 53
  captures); other graphics cards; trees 1 and 2.
- **Unconfirmed**: that the black mesh is the chasm; why the game leaves `TEX0` at 0 for it.
- **Unofficial**: `PS2X_GS_HW_OWNPAGE`, "own page", `--ownpage`, the plants' names.

### 83.6 Files

- Recomp: this section, `patches/er444_own_texture_page.patch` and its row, `README.md` (the switch).
- Patch 66's files (in `ps2xRuntime`): `src/lib/gs/gpu/gs_gpu_backend.cpp`, `er277_vk.h`, `er277_vk.cpp`, `shaders/gs/gs_common.glsl`,
  `gs_draw_par.comp`, `gs_draw_aux.comp`, `tools/er276_gs_fuzz.cpp`.
- Tree 3 has it (exe 58cec9ad); its base files equal tree 1's, so it applies there as it is.
- Outside git: `C:\rs\recomp\work_er444` (`a`, `scripts` (`gpu.py`, `mkjobs.sh`, `mkfuzz.py`, `mkplants.py`, `live.sh`), `results`, `logs`).
