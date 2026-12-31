# Ringsmith: Eternal Ring recompilation and PC port

Static recompilation and eventual PC port of **Eternal Ring** (FromSoftware, PlayStation 2, 2000), US release
`SLUS_200.15`, built with [PS2Recomp](https://github.com/ran-j/PS2Recomp) plus our own patches and scripts.

The decompilation (byte-matching C), the build, and the project's shared documents (handoff, roadmap, tracker,
usage log, rules) live in the companion repository
**[eternal-ring-decomp](https://github.com/SadBoxMan/eternal-ring-decomp)**. Both repositories share their history
up to the split (ER-110, Sun 22 Nov 2026); from then on this one holds only the port.

**No game data is included or ever will be.** You need your own copy of the US disc. Nothing from the disc, no
executable, module, asset, capture or audio is in this repository or its history.

## Status (Tue 24 Nov 2026, after ER-141)

The main executable's 3,609 functions (our decomp's split) go through PS2Recomp with 0 unhandled instructions:
3,370 recompiled, 239 bound to the runtime's HLE stubs (ER-103's count); they link into a native Windows
executable. It boots and shows both movies (ER-030), the FromSoftware logo and the title screen (as on PCSX2), runs
the attract loop, runs past NEWGAME into the opening cutscene and draws its 3D models (ER-102 / ER-103). Not yet:
speed (gameplay 7-20 FPS against 60 depending on the spot, after ER-104's speed-ups and ER-141's GS thread; the VU1
interpreter now takes almost all of the game thread's time), sound; a subtle shake on logos and movies, and one unexplained freeze after skipping a
movie (ER-030). PCSX2 memory cards can be imported as read-only copies (optional). ER-036 fixed three EE opcode bugs (`sqrt.s`, `cvt.w.s`,
128-bit address alignment; `docs/recomp_opcodes.md`); the attack animations now play normally (the `cvt.w.s` fix
did it: ER-037's blind A/B). ER-037's opcode test harness (`tools/recomp/optest/`) compares 34 opcode kernels with
PCSX2 bit for bit: the fixed opcodes agree; the VU0 divide unit, float-to-int saturation, compares on edge values
and the rounding mode still differ (`docs/recomp_opcodes.md` section 7). ER-142 added an optional GS capture
(`PS2X_GS_CAPTURE`, F9) and an offline replay benchmark (`er142_gs_replay`): a captured gameplay frame replays to the
live game's own VRAM hash every time, so GS speed work can be proven pixel-identical and timed.
ER-178 reads PlayStation pads (DualShock 4, DualSense; USB or Bluetooth, through the Windows HID API) and Xbox pads
(XInput) directly: the pad pressed last drives the game, as a DualShock 2 with its ANALOG button, pressure and
vibration (`docs/controls.md`).
ER-429 added keyboard and mouse beside the pads, with mouse free-look as an option (`PS2X_FREELOOK=1`).
ER-200 fixed mirrored sprites (the menu boxes' corner and border pieces now face the right way); the shake on
menus, logos and movies is traced but not fixed (`docs/recomp_spike.md` section 22).
ER-141 runs the CPU GS backend on its own host thread (an MTGS-style command ring; `PS2X_GS_THREAD=0` runs the
original single-thread code): the GS output is proven unchanged (every capture replays identically, live captures
made with the thread replay identically through the original code, and a check mode compared 8,400 live frames with
a synchronous GS), and gameplay frames got 11-25% cheaper; a frame now costs about max(EE + VU1, GS) and the EE + VU1
side is the larger (`docs/recomp_spike.md` section 23).
Details and every measurement: `docs/recomp_spike.md`.

## Layout

| Path | What |
|---|---|
| `tools/recomp/` | our scripts (`syms_to_csv.py`, `make_configs.py`, `opcode_scan.py`, `ps2mc.py`, the two build `.bat` files and `build_game2.bat` / `build_game3.bat` for the second and third build tree (ER-418, ER-429); the ER-104 profiler `er104_sampler.cpp` with `er104_report.py` and `er104_fps.py`; the ER-037 A/B scripts `er037_ab_*`; `build_gs_replay.bat` for the ER-142 replay tool) and one note per runtime patch (`ER-*.md`) |
| `tools/recomp/optest/` | the opcode test harness (ER-037): kernel ELF generator, PCSX2 PINE runner, recomp runner, `compare.py` |
| `patches/` | the local PS2Recomp patches, apply order and method in `patches/README.md` |
| `docs/recomp_spike.md` | the port's main record: the spike, every boot fix, runs, what is not verified |
| `docs/recomp_opcodes.md` | the EE opcode audit (ER-020) |
| `docs/vu1_recomp_design.md` | the design for recompiling the game's VU1 microprograms (ER-139) |
| `docs/gs_compute_design.md` | the design for the Hardware rendering mode: an exact compute-shader GS renderer (ER-144) |
| `docs/controls.md` | controls: keyboard and mouse (ER-429), pads (ER-178), their options, the game's pad code |
| `docs/input_design.md` | the design for keyboard, mouse with free-look, stick controls and rebinding (ER-419) |
| `LICENSE` | GPL-3.0 |

## What it needs from the decomp repository

Clone both side by side (`...\Decomp` and `...\Recomp`; the scripts default to the sibling folder `..\Decomp`).

| Port step | Reads from the decomp repository |
|---|---|
| `tools/recomp/syms_to_csv.py` | `build/SLUS_200.15.syms.elf` (the function boundaries; made by `make build/SLUS_200.15.syms.elf` or `make regress` there) |
| `tools/recomp/opcode_scan.py` | the same ELF, and the decomp's `tools/census.py` and `tools/elfutil.py`; `--decomp DIR` or `RINGSMITH_DECOMP` overrides `..\Decomp` |
| Python | the decomp's `.venv` (rabbitizer), e.g. `..\Decomp\.venv\Scripts\python.exe` |
| the original executable | `disc/extract/SLUS_200.15` there (from your own disc), copied read-only into the build tree's `work` folder for the analyzer |

## Build

The PS2Recomp tree, its MSVC build and the generated C++ stay outside git at `C:\rs\recomp` (a short path without
spaces). Steps: `docs/recomp_spike.md` section 6 (run the Python steps from this repository's root with the
decomp paths above), then the patches in order (`patches/README.md`). Native Windows: Visual Studio 2022 (MSVC
14.41) with its bundled CMake and Ninja, MSYS2 for `patch`.

## Three build trees (ER-418, Fri 11 Dec 2026; ER-429, Sat 12 Dec 2026)

Independent build trees of the game, so that port cards can build and test at the same time (LuciDin's yes, Fri 11 Dec
2026 for the second, Sat 12 Dec 2026 for the third). All hold PS2Recomp e563698 with the patches of `patches/README.md`,
the same generated C++ and the same CMake options; the second and third were made by the documented steps and checked
against `game_build` (`docs/recomp_spike.md` sections 64 and 68.4).

| | Tree 1 | Tree 2 | Tree 3 |
|---|---|---|---|
| Sources and build output | `C:\rs\recomp\game_build` (`out\game`) | `C:\rs\recomp\game_build2` (`out\game`) | `C:\rs\recomp\game_build3` (`out\game`) |
| Build | `tools\recomp\build_game.bat`, and the target scripts (`build_gs_replay.bat`, ...) | `tools\recomp\build_game2.bat [targets]` (default `ps2EntryRunner`; e.g. `er142_gs_replay er276_gs_fuzz`) | `tools\recomp\build_game3.bat [targets]` |
| Boot files and memory cards | `C:\rs\recomp\boot`; its card 1 (`boot\mc0`) is LuciDin's port save | `C:\rs\recomp\boot2`, a copy made on 11 Dec; its card 1 is a copy of that save | `C:\rs\recomp\boot3`, a copy made on 12 Dec, the same |
| Runs | `tools\recomp\run_live.ps1` as before | `run_live.ps1 -Exe C:\rs\recomp\game_build2\out\game\ps2xRuntime\ps2EntryRunner.exe -Boot C:\rs\recomp\boot2` | the same with `game_build3` and `boot3` |
| Patches (ER-452, Wed 16 Dec 2026) | 1-53, 55-57, 59-63 (57 as revised, 25424b1e) | 1-53, 56, 59, 61, 63 (the dispatcher's record; not checked by ER-452, which leaves tree 2 to ER-388) | 1-53, 55-57, 59-63, sources equal to tree 1's |

The dispatcher names in each card the tree it may build in; a card builds only in that tree. Rules across the trees:

- **One GPU job at a time across all trees** (a Hardware run, a GPU replay or matrix, a GPU test), each under the
  watchdog, proven before the run as the cards do now. **One live run at a time** (LuciDin drives one game).
- Each card keeps its own work folder, logs and pipeline cache file (`PS2X_GS_HW_PIPECACHE` pointing into its own
  folder; the game writes none unless that variable names a file).
- `boot\mc0` is never written, imported over or cleared from any tree. A memory-card import (`PS2X_MC0_IMPORT`,
  `PS2X_MC1_IMPORT`) writes `mc*_import` into the boot folder of that run.
- Read by all trees and changed by none while one builds: `C:\rs\recomp\PS2Recomp\out\rel\_deps` (raylib, imgui,
  rlImGui sources), `C:\rs\recomp\work_er277\deps` (Vulkan headers, volk, glslang), `C:\rs\recomp\patches`, the decomp's
  `disc\extract\SLUS_200.15`. Builds stay at `-j 4` each.
- **A new patch, once approved**, goes into the other trees too: apply it there by the same method
  (`patches/README.md`, "How to apply"; in every tree `ps2xRuntime/src/lib/ps2_runtime.cpp` is LF and the patches'
  hunks for it are LF), check that every file the patch touches has the same SHA-256 in all trees, rebuild, and check
  that the build log names the changed objects (after restoring a source with `cp -p`, touch it: spike 60.5). A patch
  that changes the translator or the VU1 generator needs the generated C++ regenerated (or copied) in all trees.
- The trees' exes are not byte-identical: the build embeds the tree's path (anonymous-namespace names in RTTI, the
  PDB path, the PCH symbol) and links incrementally. To compare builds across trees, compare objects or deterministic
  relinks (spike 64.3), not the exes' SHA-256.

## Renderer settings (ER-358, Sun 6 Dec 2026)

The renderer is a player setting of the as-shipped port, not an EX option. With nothing set the game runs the
**Hardware** renderer (an exact Vulkan compute-shader GS renderer, `docs/gs_compute_design.md`) with its
hardware-float tile raster (`hf`); both are proven bit-identical to Software (replay matrix and fuzzer, `docs/recomp_spike.md`).

| Environment variable | Value | Effect |
|---|---|---|
| `PS2X_GS_RENDERER` | unset or `hardware` | Hardware (the game's default) |
| | `software` | Software, the CPU renderer the proofs run against |
| `PS2X_GS_HW_ARITH` (Hardware only) | unset or `hf` | hardware float where proven, soft float for the rest (the default) |
| | `sf` | soft float throughout (much slower) |
| `PS2X_GS_HW_HFRASTER` (Hardware with `hf` only) | unset | the fastest tile raster (the default, ER-420) |
| | `cover` / `ballot` / `old` | the rasters before it (ER-348 / ER-324 / ER-281), the same picture |
| `PS2X_GS_HW_HOST` (Hardware only) | unset or `new` | the GS thread's faster host code (the default, ER-316) |
| | `old` | the original host code, the same picture |
| `PS2X_GS_HW_OWNPAGE` (Hardware only) | unset | a primitive drawing into its own texture page runs in parallel (the default, ER-444) |
| | `ordered` | on one GPU thread, as before (much slower, the same picture) |
| `PS2X_VU1_BULK` | unset or `1` | the VU1 programs' packet transfers in bulk (the default, ER-377) |
| | `0` | one call per VU cycle (the original) |
| `PS2X_VU1_TIGHT` | unset or `1` | the VU1 programs' tight path (the default, ER-378) |
| | `0` | the path before it, the same results |
| `PS2X_DMA_CHAIN_POOL` | unset or `1` | source-chain DMA buffers kept between transfers (the default, ER-413) |
| | `0` / `check` | the original code / both, compared at every transfer |
| `PS2X_GS_PUBLISH` | unset or `1` | the GS thread's ring published in batches (the default, ER-370) |
| | `0` / `check` | one publication per record (the original) / batched, every record checked on the GS thread |
| `PS2X_VU1_HOMES` | unset or `1` | on the tight path, the VU1 programs' `runHomes` (the default, ER-379) |
| | `0` | ER-378's `runTight`, the same results |

A graphics card without Vulkan's subgroup ballot or shuffle operations gets the older, slower tile raster (the same picture,
ER-437); the log names what is missing.

If the Hardware renderer cannot start (no Vulkan 1.3 device, no subgroup arithmetic, a start-up self-test difference) or loses its device
during the run, the game falls back to Software and says so in its log. The start-up log line `[er277] renderer: ...`
and the window title (`Eternal Ring | Hardware (HF) | 60 FPS (VBlank 60)`) name the renderer and arithmetic in use.
The offline tools (`er142_gs_replay`, `er276_gs_fuzz`) keep Software as their default, so they never start GPU work
unless asked. The live-run script `tools/recomp/run_live.ps1` takes `-Renderer software` and `-Arith sf`.

## Window settings and the settings file (ER-427, Sun 13 Dec 2026)

| Environment variable | Value | Effect |
|---|---|---|
| `PS2X_WINDOW_MODE` | `windowed` / `borderless` / `fullscreen` | Alt+Enter switches while playing |
| `PS2X_WINDOW_SIZE` | `1280x960` | the picture's area of the window, in pixels; made smaller if it does not fit |
| `PS2X_WINDOW_MONITOR` | `primary`, or a monitor's top-left corner, `1920,0` | centred there |
| `PS2X_SETTINGS` | a file | reads this `ringsmith.ini` (the launcher sets it) |

With none of them set the window opens at (2020, 100), or in the middle of the main monitor when no monitor is there. A
variable wins over the file. The game looks for `ringsmith.ini` beside itself only when it is started without arguments.

## Picture settings (ER-428, Mon 14 Dec 2026)

| Environment variable | Value | Effect |
|---|---|---|
| `PS2X_ASPECT` | unset or `square` / `4:3` / `stretch` | the picture's shape: square pixels, a TV's, the whole window |
| `PS2X_FILTER` | unset or `sharp` / `smooth` / `crisp` | how it is enlarged: nearest pixel, bilinear, sharp pixels of even width |
| `PS2X_VSYNC` | unset or `0` / `1` | one drawn picture per refresh of the monitor; the game's speed stays the same |
| `PS2X_WIDE` | unset or `off` / `16:9` | the wide view (ER-445): the game draws more to both sides, shown at 16:9; it decides the shape whatever `PS2X_ASPECT` says. The HUD, text and menus keep their shape; the title, logos, loading screens, the menus from the title and the movies are shown 4:3 with black sides (ER-446). File key `[video] wide_view` |
| `PS2X_WIDE_HUD` | `edges` (default) / `middle` | with the wide view: the HUD at the picture's edges (top left and top right; the places are ours, Unofficial) or in the 4:3 middle with the menus and text (ER-446). File key `[video] wide_hud` |

With none of them set the picture is the one of always. The launcher has them as Picture shape, Scaling and Vsync.

## Sound settings (ER-384, Sat 12 Dec 2026)

Movies, music, effects and spoken lines are heard with `PS2X_AUDIO=1` (`docs/sound_design.md`). Since ER-451 (spike 80) the sound chip runs in
every run; muted means no audio device, nothing else. Since ER-388 (spike 81) music and effects go through the chip's reverb, as the game
sets it; spoken lines and movies stay dry.

| Environment variable | Value | Effect |
|---|---|---|
| `PS2X_AUDIO` | unset or `0` | muted: no audio device; the sound chip still runs (ER-451) |
| | `1` | the sound card (`run_live.ps1 -Sound`) |
| `PS2X_SPU2` | `1` / `0` | the sound chip on / off whatever else is set |
| `PS2X_SPU2_MUTED` | unset or `1` | the sound chip in muted runs too (ER-451) |
| | `0` | muted runs without the chip, as before (patch 61's rule; each spoken line costs about 100 ms) |
| `PS2X_AUDIO_WAV` | a file | records the chip's exact output (disc audio: never into git) |
| `PS2X_SPU2_DRIVER` | unset or `1` | with the sound chip the game's own music and effects driver runs (ER-386) |
| | `0` | the driver never ticks, as before |
| `PS2X_SPU2_VOICES` | unset or `1` | with the sound chip, music and effects are heard (ER-387; with the reverb since ER-388) |
| | `0` | the driver runs silently, as before (no reverb either) |
| `PS2X_SPU2_REVERB` | unset or `1` | with the sound chip, the reverb of both cores (ER-388) |
| | `0` | everything dry, as before |
| `PS2X_SPU2_SWEEPS` | unset or `1` | main volume sweeps (ER-388; the game's one cannot be heard) |
| | `0` | a sweep keeps the volume, as before |
| `PS2X_VOICE_LINES` | unset | with the sound chip (every run since ER-451) the characters' spoken lines play (ER-385) |
| | `0` | no spoken lines, as before (each line costs about 100 ms on the game thread) |
| `PS2X_IOP_IDLE` | unset | the IOP skips slices in which nothing is due, with the sound chip on (every run since ER-451) |
| | `1` / `0` / `check` | always / never / both ways, compared |
| `PS2X_SPU2_CAPTURE` | a file | records everything that reaches the chip (disc audio: never into git) |
| `PS2X_AUDIO_VOLUME`, `PS2X_AUDIO_BUFFER_MS` | 0 to 100; 10 to 500 (60) | volume of what is heard; output buffer |
| `PS2X_IOP_FREE` | unset or `1` | IOP memory is freed and reused (the default) |
| | `0` | the original: nothing is ever freed |

## Licence

GPL-3.0 (see `LICENSE`), the licence of PS2Recomp, whose runtime the port links and patches (decided by the project
owner, Sun 22 Nov 2026).
