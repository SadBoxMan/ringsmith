# ER-142 local change to PS2Recomp: GS capture and deterministic replay (description only)

This file describes, in our own words, the fourteenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-142 on Mon 23 Nov 2026. It changes seven runtime files and the runtime's CMake file, and adds two runtime
files and one tool. The diff is `patches/er142_gs_capture.patch` (working copy
`C:\rs\recomp\patches\er142_gs_capture.patch`). Kind: diagnostic, off by default. With `PS2X_GS_CAPTURE` unset the
game runs as before (one relaxed atomic load per GS call is the only extra work; no result changes).

Findings, runs and numbers: `docs/recomp_spike.md` section 19.

## What it is for

A capture is one or more game frames of GS input, recorded inside the running port, that the offline tool
`er142_gs_replay` feeds again through the same GS frontend and CPU backend, as often as wanted, without the game,
the EE, VU1 or the IOP. The tool hashes the GS local memory (SHA-256) at the end and compares it, and every presented
frame, with what the live game produced. So a change to the GS code (ER-141's GS thread, ER-143's faster rasteriser,
any GS fix) can be proven pixel-identical, and timed, on exactly the same input, A against B.

## To reproduce

1. Apply patches 1 to 13 in the order of `patches/README.md`, then `er142_gs_capture.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -u` with the files' own line ends: CRLF except `ps2_runtime.cpp`, like patch 12).
   SHA-1 ee21782c.... Checked: applies to copies of the after-13 files giving `game_build`'s files byte for byte, and
   reverse-applies on `game_build`. The scripts that made the edits are in `C:\rs\recomp\work_er142\scripts\`.
2. Build the game with `tools/recomp/build_game.bat` (the frontend header is included by `ps2_runtime.h`, so every
   generated file recompiles once), and the replay tool with `tools/recomp/build_gs_replay.bat`. The tool's CMake
   target `er142_gs_replay` is `EXCLUDE_FROM_ALL` and links the same `ps2_runtime` library as the game, so it runs
   the very object code the game runs (RelWithDebInfo, `/Ob2`, `/fp:precise`).

## Using it

| Step | How |
|---|---|
| Turn the recorder on | `PS2X_GS_CAPTURE=<folder>` (Ringsmith's folder, LuciDin 23 Nov 2026: `E:\Claude\Project Ringsmith\captures\gs`; captures are game data and never go into git). `PS2X_GS_CAPTURE_FRAMES=N` (1 to 600, default 1) frames per capture |
| Arm it | F9 in the game window, or `PS2X_GS_CAPTURE_AT=<guest VBlank tick>` (arms once that tick is reached). Each arm gives one capture; arm again for the next |
| When it records | From the first GS call after the next buffer swap (DISPFB1 changes: one finished game frame) to the N-th swap after that. The console log (stderr) prints `[er142] capture K started / written: <file>, ops, bytes, end VRAM SHA-256` |
| Replay | `er142_gs_replay <file> [--repeat N] [--dump-vram FILE] [--dump-frame FILE.ppm] [--quiet]`: N replays (default 5), each from the captured start state; prints ms per replay, the presenter's share, the end-VRAM SHA-256 and every mismatch with the live run. Exit 0 = all replays equal the live run and each other, 1 = a mismatch, 2 = file or usage error |
| A/B | Build A, replay; build B (or set a runtime switch such as `PS2X_SPEEDUPS`), replay the same file; the hash must stay the live one, the time is the comparison |
| Compare two captures | `er177_gs_diff.py diff A B` (ER-177, `ER-177_gs_diff.md`): names the first differing start-state field, op record (GIF tag, register, value) or local-memory region; `summary` for many pairs or frames |

## What is recorded

The GS frontend (`GS` in `gs_frontend.cpp`) is the single entry point of every GS input in this runtime: GIF
packets from PATH3 DMA and the GIF arbiter, PATH1 XGKICK packets from the VU1 interpreter, PATH2 through the
arbiter, A+D writes made by HLE libgraph code (`writeRegister`), native image uploads and packed packets from
`ps2_memory.cpp`, framebuffer clears, GS resets, local-to-host reads, and the presenter's latch. The recorder sits in
those public methods, so it sees everything in the order the calls took the GS lock.

| Part | Content |
|---|---|
| Start state | The frontend's members (contexts, PRIM / PRMODE, current vertex values and the vertex queue, TEXA, TEXCLUT, transfer registers, the preferred display source); the CPU backend's state (CLUT buffer, CBP0 / CBP1, the texture page cache with its 8 KiB page, which is real state because only TEXFLUSH and resets invalidate it, the transfer command and progress, the local-to-host buffer); the 4 MiB of local memory; the 20 privileged registers; the host MXCSR |
| Op stream | Every top-level call with its arguments and data (13 record kinds, table below). A privileged-register record is written whenever PMODE, SMODE2, DISPFB1/2, DISPLAY1/2 or BGCOLOR changed since the last record (they are written by the EE outside the GS, and the presenter reads them); an MXCSR record whenever the host rounding mode changed (PATH1 drawing runs inside the VU1 interpreter, which sets round-toward-zero; PATH3 runs in round-to-nearest) |
| Live results | Each latch's presented frame (size, source, SHA-256 of the pixels), each local-to-host read (count, SHA-256), each call result (packed packet accepted, clear done), and at the end the live local memory itself (4 MiB) with its SHA-256 |

While a capture records, the presenter holds the GS lock for its whole latch, so each presented frame is taken at
one exact point of the stream (otherwise its VRAM snapshot can fall between two primitives of the game thread). This
changes host timing only, only while recording, and only on the presenter thread.

Not recorded: read-only calls (`ReadVram`, debug snapshots, getters), the debug history (diagnostics), and anything
outside the GS (EE, VU1, IOP state). A capture replays the GS, not the game.

## File format, version 1 (`.er142gs`, little-endian)

| Field | Bytes |
|---|---|
| magic `ER142GSC` | 8 |
| format version (1) | u32 |
| layout fingerprint: count, then `sizeof` of GSContext, GSVertex, GSPrimReg, GSTexaReg, GSTexClutReg, GSBitBltBuf, GSTrxPos, GSTrxReg, GSFrameReg, GSTransferCommand, GSTransferSnapshot, GSRegisters | u32 + 12 x u32 |
| meta text (`key=value` lines: writer, local time, `PS2X_SPEEDUPS`, frames, end tick) | u32 length + text |
| start VBlank tick, frames asked, frames recorded, start MXCSR | u64, u32, u32, u32 |
| privileged registers (pmode, smode1, smode2, srfsh, synch1, synch2, syncv, dispfb1, display1, dispfb2, display2, extbuf, extdata, extwrite, bgcolor, csr, vsyncTick, imr, busdir, siglblid) | 20 x u64 |
| frontend state (tag `FE01`, members as raw bytes) | u32 length + bytes |
| backend state (tag `CPU1`) | u32 length + bytes |
| start local memory | u32 length + 4 MiB |
| op stream: length, record count, records | u64, u64, bytes |
| end local memory (live) | u32 length + 4 MiB |
| SHA-256 of the end local memory | 32 |

Each record: u8 kind, u32 payload length, payload.

| Kind | Call | Payload |
|---|---|---|
| 1 GifPacket | `processGIFPacket` | u32 size, data |
| 2 NativePackedGif | `processNativePackedGIFPacket` | u8 live result, u32 size, data |
| 3 UploadImageNative | `uploadImageNative` | u64 BITBLTBUF, TRXPOS, TRXREG, TRXDIR, u32 size, data |
| 4 WriteRegister | `writeRegister` | u8 register, u64 value |
| 5 ResetBackend | `resetBackendState` | none |
| 6 Reset | `reset` | none |
| 7 Latch | `latchHostPresentationFrame` | u64 VBlank tick, u8 has frame, u32 width, height, display FBP, source FBP, u8 used preferred, u32 pixel bytes, 32-byte SHA-256 |
| 8 ClearFbContext | `clearFramebufferContext` | u32 context, u32 RGBA, u8 live result |
| 9 ClearActiveFb | `clearActiveFramebuffer` | u32 RGBA, u8 live result |
| 10 ConsumeLocalToHost | `consumeLocalToHostBytes` | u32 max bytes, u32 live count, 32-byte SHA-256 of the bytes |
| 11 WriteVram | `WriteVram` | u32 psm, base, bw, x, y, value |
| 12 Priv | (privileged registers changed) | u64 pmode, smode2, dispfb1, display1, dispfb2, display2, bgcolor |
| 13 Mxcsr | (host MXCSR changed) | u32 |

The state blobs hold the GS structs as raw bytes, so a capture is tied to the struct layouts: the tool refuses a file
whose fingerprint differs from its own build. A change that alters those structs (or the members listed in
`ER142_FRONTEND_MEMBERS`) needs a new format version and new captures; a change inside the rasteriser does not.

## The changes

| File | Change |
|---|---|
| `include/runtime/gs/er142_gs_capture.h`, `src/lib/gs/er142_gs_capture.cpp` (new) | The recorder (`er142::Capture`), the format constants, SHA-256, the privileged-register and MXCSR helpers |
| `gs/gs_frontend.cpp`, `gs_frontend.h` | `ER142_SCOPE` at the top of every input method (records only the outermost call per thread); the latch holds the lock while recording; `er142SaveState` / `er142LoadState` / `er142PresentationDigest` / `er142PrivTick`; `init` constructs the recorder (reads the environment once) |
| `gs/gs_backend.h` | Virtual `SaveCaptureState` / `LoadCaptureState`, default "not supported" (a future GPU backend must add them to be captured) |
| `gs/gs_cpu_backend.cpp`, `.h`, `gs_texture_page_cache.h` | The CPU backend's state save / load; the page cache gets `Bytes`, `PageBase`, `Restore` |
| `ps2_runtime.cpp` | F9 in the host window arms a capture (only with `PS2X_GS_CAPTURE` set) |
| `CMakeLists.txt` | `er142_gs_capture.cpp` in `ps2_runtime`; target `er142_gs_replay` (`EXCLUDE_FROM_ALL`) |
| `tools/er142_gs_replay.cpp` (new) | The replay benchmark |

## Not verified / Unconfirmed

- A capture whose stream contains native packed packets, native uploads, clears, resets or a non-empty local-to-host
  read: none of the five captures so far had one (their ops are GIF packets, latches, MXCSR changes and one empty
  local-to-host read), so those replay paths ran only in the decoder, not against a live result.
  **Correction (ER-177, Tue 24 Nov 2026):** the local-to-host read is not empty. Captures 0, 1, 3 and 4 each hold
  one `ConsumeLocalToHost` record (op 3) that asked for 128 bytes and returned 128, with a digest that is not the
  SHA-256 of 128 zero bytes (capture 2 has none). Since `er142_gs_replay` compares the returned count and digest
  with the live ones and reported no mismatch (section 19.3), the non-empty local-to-host path has met a live result
  four times. The other paths listed above still have not.
- Multi-frame captures (`PS2X_GS_CAPTURE_FRAMES` > 1) and `PS2X_GS_CAPTURE_AT` were not run.
- The swap boundary assumes one DISPFB1 change per game frame (as ER-104's counters found in gameplay); a scene that
  changes DISPFB1 more often would give shorter captures.
