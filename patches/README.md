# Local PS2Recomp patches

Our changes to [PS2Recomp](https://github.com/ran-j/PS2Recomp) (GPL-3.0) at commit **e563698** ("GIF: treat FLG=3
like IMAGE everywhere a GIFtag is parsed (#384)"), made by the Ringsmith cards named in each file. Until ER-110
(Sun 22 Nov 2026) they lived only in `C:\rs\recomp\patches\`; that folder stays the working copy for the build tree.
Each card's notes are in `tools/recomp/ER-*.md` and `docs/recomp_spike.md` (the section named below).

## Apply order

| # | File | Kind | Card, what it does | Base | SHA-1 |
|---|---|---|---|---|---|
| 1 | `er018_movie_boot.patch` | fix | ER-018: priority-0 threads, libmpeg Background callback, `sceGsSetDefDispEnv` PMODE (spike 8) | e563698 | 929e44d0 |
| 2 | `er008_er018_local_run_tweaks.patch` | run convenience | ER-008 / ER-018: window on the secondary monitor, no audio device, debugger panel hidden at start (F1) (spike 8.6) | e563698 | ad1c7241 |
| 3 | `er029_vblank.patch` | fix | ER-029: guest VBlank follows host time (spike 9) | after 1 | 0bd1aee6 |
| 4 | `er043_mpeg_isend.patch` | fix | ER-043: HLE `sceMpegIsEnd` accepts the demuxed stream end for `sceRead` games (spike 10) | after 1 | 1d73ebcb |
| 5 | `er046_mpeg_seqend.patch` | fix | ER-046: video ends at a trailing sequence end code (spike 11) | after 4 | 20013ace |
| 6 | `er058_gs_dma.patch` | fix | ER-058: five GS / DMA faults (LoadImage address, D2 chain mode, PutDrawEnv, SetDefClear, GS reset) (spike 12) | after 5 | 61b6d8de |
| 7 | `er058_local_run_nopad.patch` | run convenience | ER-058: `PS2X_NO_PAD_INPUT=1` ignores the host pad and keyboard (spike 12.6) | after 6 | cf343911 |
| 8 | `er074_local_run_audio.patch` | run convenience | ER-074: `PS2X_AUDIO=1` opens the audio device; muted stays the default (spike 13.6) | after 2 | f5997866 |
| 9 | `er099_mc_import.patch` | feature (optional at run time) | ER-099: `PS2X_MC0_IMPORT` / `PS2X_MC1_IMPORT` import a PCSX2 card as a read-only copy (spike 14) | e563698 | 95efca17 |
| 10 | `er103_libvu0_vf0.patch` | fix | ER-103 / ER-102: vf0 = (0, 0, 0, 1) in every CPU context (threads too), `sceVu0ClipScreen` / `ClipScreen3` / `ClipAll` handlers as the shipped code (spike 15; the other libvu0 fixes are in `make_configs.py`) | e563698 | 7a74024c |
| 11 | `er030_zte_off.patch` | fix | ER-030: TEST.ZTE = 0 means no depth test and no Z write (the movie pictures draw) (spike 16) | after 6 | 7f04cab9 |
| 12 | `er104_speed.patch` | speed-up (no result change; `PS2X_SPEEDUPS=0` = original code) | ER-104: VU1 commit pass skipped while nothing is due, XGKICK without the 64 KiB clear, exact inline `lroundf` in bilinear filtering, CMake option `PS2X_RUNTIME_OB2` (`/Ob2` for the runtime; ON in `tools/recomp/build_game.bat`) (spike 17) | after 11 | e887a7b5 |
| 13 | `er036_opcode_fixes.patch` | fix | ER-036: `sqrt.s` reads ft (was `$f0`), `cvt.w.s` truncates toward zero and saturates (was round to nearest), `lq` / `sq` / `lqc2` / `sqc2` drop the low 4 address bits, with a counter of unaligned addresses per PC (`PS2X_LOG_UNALIGNED128=1` prints them); translator and runtime macros, so `ps2_recomp` is rebuilt and the C++ regenerated (spike 18) | e563698 | abba3179 |
| 14 | `er142_gs_capture.patch` | diagnostic (off by default) | ER-142: GS capture (`PS2X_GS_CAPTURE=<folder>`, F9 or `PS2X_GS_CAPTURE_AT` arms; one game frame per capture by default) and the offline replay benchmark `er142_gs_replay` (CMake target, not built by default; `tools/recomp/build_gs_replay.bat`): replays a capture through the same GS frontend and CPU backend, hashes local memory and compares it and every presented frame with the live run (spike 19, `tools/recomp/ER-142_gs_capture.md`) | after 13 | ee21782c |
| 15 | `er178_native_pads.patch` | feature (the default pad path; `PS2X_PAD=raylib` = the original code) | ER-178: Sony pads (DualShock 4, DualSense) over the Windows HID API, USB and Bluetooth, and Xbox pads over XInput; the pad pressed last drives pad 1, keyboard added; the DualShock 2's ANALOG button (PS / Guide), pressure bytes after `scePadSetButtonInfo` and both motors (`scePadSetActAlign` / `SetActDirect`); EX options `PS2X_PAD_START_ANALOG`, `PS2X_PAD_ANALOG_TRIGGERS`, `PS2X_PAD_STICK_AS_DPAD` (spike 20, `docs/controls.md`, `tools/recomp/ER-178_native_pads.md`) | after 14 | 79629ce5 |
| 16 | `er200_sprite_flip.patch` | fix (as-shipped path, default on; `PS2X_SPRITE_FLIP=0` = the original code) | ER-200: a sprite whose two vertices come right to left or bottom to top is drawn with its texture mirrored, as on the GS (each vertex keeps its own texture coordinate); upstream sorted the corners but not the texture coordinates, so the menu boxes showed the same corner piece everywhere (spike 22, `tools/recomp/ER-200_sprite_flip.md`) | after 15 | a218291f |
| 17 | `er141_gs_thread.patch` | speed-up (as-shipped path, proven; default on; `PS2X_GS_THREAD=0` = the original single-thread code, `check` = proof mode) | ER-141: the CPU GS backend runs on its own host thread (`GsThread`), fed by a 32 MiB command ring (an MTGS-style queue); the GS frontend (registers, SIGNAL / FINISH / LABEL, privileged registers, the ER-142 hook) stays on the calling thread; readbacks (local-to-host, ReadVram, capture state) drain first; the presenter's VRAM snapshot is a ring command; the caller's MXCSR travels with the commands; `PS2X_GS_THREAD_LAG` (VBlanks the GS may fall behind, default 8); the replay tool drains before timing and prints a digest of all presented frames (spike 23, `tools/recomp/ER-141_gs_thread.md`); revised by ER-231: the worker spins 128 pauses and a sleeping worker is woken at 16 KiB queued, a VBlank tick or a waiter's kick (same results, 16-22% less process CPU; spike 24) | after 16 | b333b091 |
| 18 | `er143_gs_raster.patch` | speed-up (as-shipped path, proven; default on; `PS2X_GS_RASTER=0` = the original per-pixel code, `check` = proof mode) | ER-143: a faster CPU rasteriser with the same output: triangles and sprites drawn with the draw state decoded once per primitive, inlined swizzled local-memory access (same templates and tables, `GSMem::PageTable<psm>()`), a decoded CLUT, lerpChannel for four channels in one SSE register with ER-104's exact rounding, the texture page cache's 8 KiB copy deferred until its page is written or the cache is used another way (`TexturePageCache::ResolveLazy` / `Settle`), sprite texture coordinates once per column / row; `PS2X_GS_RASTER=check` turns ER-141's check mode on with the original rasteriser in the shadow backend (spike 25, `tools/recomp/ER-143_gs_raster.md`) | after 17 | 9ff90c0f |
| 19 | `er253_gs_upload.patch` | speed-up (as-shipped path, proven; default on, with patch 18's switch: `PS2X_GS_RASTER=0` = the original upload loop, `check` = proof mode) | ER-253: host-to-local uploads (`UploadImage`) written by loops specialised per destination psm instead of one function-table write and one switch per pixel: the same writes (`PixelStorageTraits<psm>::Write`'s address expression and store, the same swizzle table) in the same order, the page number and table row taken once per run of pixels within one transfer row and one page column, the transfer state left as the per-pixel loop leaves it, one `Settle` of ER-143's deferred page copy per upload (spike 26, `tools/recomp/ER-253_gs_upload.md`) | after 18 | 88baa284 |
| 20 | `er145_gs_present.patch` | speed-up (as-shipped path, proven; default on; `PS2X_GS_PRESENT=0` = the original latch, `check` = proof mode) | ER-145: the presenter's latch copies only the 8 KiB pages of local memory its conversion can read (each page under every frame it may read, and the page after), converts with inlined swizzled reads and without clearing the whole frame first, and reuses the frame buffer; the same frames (spike 27, `tools/recomp/ER-145_gs_present.md`). Also: the replay tool prints the presented-frame hashing time (`digest`), and two runtime build options, both OFF: `PS2X_RUNTIME_LTCG` (`/GL` + `/LTCG`; opt-in until ER-139 can compare VU1 under it) and `PS2X_RUNTIME_AVX2` (`/arch:AVX2`, EX study) | after 19 | 1cf2be57 |

Patch 13 (ER-036) changes the translator as well as the runtime: after applying it, rebuild `ps2_recomp` and
regenerate the C++ (`tools/recomp/ER-036_opcode_fixes.md`). The fixes keep the as-shipped path where the runtime offers a choice; the run conveniences change only how a local
run looks (window position, input, sound) and are optional. The capture (14) does nothing unless `PS2X_GS_CAPTURE` is set. The sprite fix (16) is on by default; `PS2X_SPRITE_FLIP=0` runs the original sprite code. The presenter change (20) is on by default; `PS2X_GS_PRESENT=0` runs the original latch and `PS2X_GS_PRESENT=check` compares the two at every latch (spike 27). The faster rasteriser (18) and the upload loops (19) are on by default; `PS2X_GS_RASTER=0` runs the original per-pixel code (both) and `PS2X_GS_RASTER=check` draws with the new one and compares it with the original in ER-141's shadow backend at every presented frame and readback (spike 25.3). The GS thread (17) is on by default; `PS2X_GS_THREAD=0` runs the original single-thread code and `PS2X_GS_THREAD=check` compares the threaded GS with a synchronous shadow GS at every presented frame and readback (spike 23.2). The pads (15) are the default input path; `PS2X_PAD=raylib` runs the runtime's original pad code. The speed-up (12) changes host time only; `PS2X_SPEEDUPS=0`
runs the original code and `PS2X_SPEEDUPS=check` re-checks that nothing changes (spike 17.3).

## How to apply (checked by ER-110, Sun 22 Nov 2026)

Two formats, because the cards wrote them two ways: files with `index` lines are `git diff` output with LF lines;
the others (3, 5, 6, 7, ER-030's 11, ER-104's 12, ER-142's 14, ER-178's 15, ER-200's 16, ER-141's 17, ER-143's 18, ER-253's 19 and ER-145's 20) are `diff -u` output with CRLF lines (14 keeps each file's own line ends: `ps2_runtime.cpp` is LF), like the CRLF checkout they were made on. On a fresh
CRLF checkout of e563698 (Git for Windows default `core.autocrlf=true`), in order:

```
git -C C:\rs\recomp\PS2Recomp checkout e563698
rem files with "index" lines (1, 2, 4, 8, 9, 10, 13):
git apply --ignore-whitespace <patch>
rem the plain diffs (3, 5, 6, 7, 11, 12, 14, 15, 16, 17, 18, 19, 20), MSYS2 GNU patch:
patch -p1 --binary < <patch>
```

ER-110 applied all nine this way to a fresh clone of e563698: every one applied, and 11 of the 12 changed files are
byte-identical to `C:\rs\recomp\game_build`'s; the twelfth, `ps2xRuntime/src/lib/ps2_runtime.cpp`, has the same
content with CRLF line ends where `game_build`'s copy is LF. The `.gitattributes` rule `patches/*.patch -text` keeps
the bytes of these files as they are.
