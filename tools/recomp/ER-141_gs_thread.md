# ER-141 local change to PS2Recomp: the GS on its own host thread (description only)

This file describes, in our own words, the seventeenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-141 on Tue 24 Nov 2026. It changes five runtime files and the runtime's CMake file, adds two runtime files,
and extends the ER-142 replay tool. The diff is `patches/er141_gs_thread.patch` (working copy
`C:\rs\recomp\patches\er141_gs_thread.patch`). Kind: speed-up, as-shipped path (every guest-visible result unchanged,
proven); default on, `PS2X_GS_THREAD=0` runs the original single-thread code.

Findings, proofs and numbers: `docs/recomp_spike.md` section 23.

## What it does

Before, one host thread (`GameThread`) ran the EE, VU1, the IOP, the GS frontend and the CPU GS backend's
rasteriser one after the other, so a gameplay frame cost their sum (ER-104: about 65 ms, of which the GS backend about
24 ms). Now the CPU GS backend runs on its own thread (`GsThread`), fed through a command ring as PCSX2's MTGS does, and
a frame costs about the larger of the two sides.

The cut is between the GS frontend and the raster backend:

- **Stays on the calling thread: the GS frontend** (`GS` in `gs_frontend.cpp`): GIF tag parsing, every GS register and
  the vertex queue, SIGNAL / FINISH / LABEL (they set CSR and SIGLBLID at once, as before), the privileged registers
  written through A+D, the preferred display source, the ER-142 capture hook. So everything the guest can read from the
  GS without reading GS memory keeps its exact timing and order.
- **Moves to the GS thread: the calls into the raster backend** (`GSRasterBackend`): `Submit` (draw), `LoadClut`,
  `BeginTransfer` (also local-to-local and the local-to-host copy into its buffer), `UploadImage`, `TextureFlush`,
  `ClearFramebuffer`, `WriteVram`, `Reset`, `Flush`, `Sync`. The frontend writes each call with its arguments (the
  primitive batch, the transfer command, a copy of the image bytes) into the ring; the GS thread executes them in
  ring order. Every producer writes under the frontend's state lock, so ring order is lock order: the order the
  single-thread path called the backend in.
- **The host rounding mode travels with the calls.** PATH1 drawing runs inside the VU1 interpreter, which sets
  round-toward-zero, PATH3 in round-to-nearest; the rasteriser's float maths depends on it. The producer writes an
  MXCSR record whenever its MXCSR control bits (DAZ, masks, rounding, FTZ; not the sticky flags) differ from the last
  record's, and the GS thread loads them before the following calls.

## Where the guest (or the presenter) waits for the GS thread

| Point | Code | What happens |
|---|---|---|
| Local-to-host (StoreImage) | HLE `sceGsExecStoreImage` (`Kernel/Stubs/GS.cpp`) sends TRXDIR = 1 through the GIF, then `GS::consumeLocalToHostBytes` | The transfer is queued in order; `consumeLocalToHostBytes` drains the ring, then reads the buffer on the calling thread as before. This runtime has no other local-to-host path (no GIF FIFO read) |
| `GS::ReadVram` | frontend | drains, then reads (no caller in this build) |
| Clear results | HLE `sceGsSwapDBuff` (`GS.cpp`) via `GS::clearFramebufferContext`; `clearActiveFramebuffer` | The result depends on the context alone; the frontend answers from `GSCpuBackend::PredictClearFramebuffer` (the same test `ClearFramebuffer` now uses) and queues the clear; the GS thread compares the clear's own result with the answer and reports any difference |
| Presenter latch | `GS::latchHostPresentationFrame` (main thread, `ps2_runtime.cpp`) | The request (privileged registers, contexts) is built and a VRAM snapshot command queued under the state lock, so both are of the same point of the stream; the presenter waits for that command, then converts the snapshot as before (`PresentFromSnapshot`, the second half of `Present`) |
| GS reset | HLE `sceGsResetGraph` -> `GS::resetBackendState`; `GS::reset` | queued (Flush, Sync, Reset), in order |
| ER-142 capture | `GS::er142SaveState` (capture start and end), `er142LoadState` (replay) | drain first |
| Debug VRAM snapshot | `GS::snapshotVRAM` | drains |
| Backend swap, re-init | `GS::setRasterBackend`, `GS::init` | thread ended (drained) and started again |
| Privileged registers, CSR, IMR, SIGLBLID | `ps2_memory.cpp` (`gsRegPtr`, `writeCsrHalf` / `writeCsrFull`), the scheduler (`EeScheduler.cpp`: FIELD, VBlank bits, `vsyncTick`), the frontend's SIGNAL / FINISH / LABEL | no wait needed: none of them is written or read by the backend |
| FINISH | frontend | `Flush` + `Sync(Finish)` are queued (both do nothing in the CPU backend) and CSR.FINISH is set at once, as before. The guest can then see the drawing only through a readback, which waits |

Not waited for, debug only: `GS::getDebugSnapshot` and the debug history read the backend's transfer progress
without draining, so the debug panel can show the GS thread's progress instead of the frontend's point.

Nothing was found that cannot be made exact. Fallbacks to the synchronous path: an image upload larger than 8 MiB is
not queued (the ring drains and it runs on the calling thread); a backend that does not declare
`SupportsWorkerThread` (only the CPU backend does) runs single-threaded.

The GS thread may fall behind the producer by at most `PS2X_GS_THREAD_LAG` guest VBlanks (default 8): beyond that the
producer waits. This bounds the presenter's latency only; no result depends on it.

## Waiting and waking (ER-231, Wed 25 Nov 2026)

ER-231 tuned when the GS thread runs, not what it runs (spike doc 24). The worker spins 128 `pause` instructions
(about 4 us on the i7-14700K) before it sleeps; ER-141 spun 1,024. A sleeping worker is woken only once 16 KiB are
queued, at a VBlank-tick record, or when any thread waits for it: `waitConsumed` first sets a kick flag and wakes a
sleeping worker, then spins and blocks as before. ER-141 woke it on every commit, about 4,000 to 8,000 times a
second in gameplay. Every readback still waits for everything queued before it, so no result can change: the same
replays and live check mode prove it. Measured by in-run A/B: FPS unchanged in the save room, the cave corridor, the
beach and the NEWGAME cutscene; process CPU 16-22% lower, GS thread CPU 40-60% lower. The constants are
`kWorkerSpin` and `kWakeBytes` in `er141_gs_thread.cpp`; there is no switch for them.

## Switches

| Variable | Values |
|---|---|
| `PS2X_GS_THREAD` | unset or `1` = on (default); `0` = the original single-thread path; `check` = on, plus a shadow `GSCpuBackend` with its own copy of local memory that receives every backend call at once on the calling thread (the original path) and is compared with the threaded backend at every presented frame (pixels and metadata), every readback (bytes) and every clear result, plus a full compare of local memory and backend state (CLUT, texture page cache, transfer command and state, local-to-host buffer and position, field by field) at each of those points; mismatches print `[er141] CHECK MISMATCH`, differences in struct padding only are counted apart (they occur at GS resets: the backend assigns its transfer structs from a temporary whose padding comes from the executing thread's stack; no code reads padding), and a summary prints every 600 compares and at exit |
| `PS2X_GS_THREAD_LAG` | 1 to 120 guest VBlanks the GS thread may fall behind (default 8) |

The console prints `[er141] GS thread: <mode>` once at start.

## Evidence (spike doc 23)

- `er142_gs_replay`: the 5 ER-142 captures and ER-200's 3 movie / logo captures give the same end-VRAM SHA-256 and the
  same presented frames with the thread off, on and in check mode, with the sprite fix on and off, as the tool built
  before ER-141.
- Two captures recorded live with the thread on replay with the thread off (the original path) to their live end VRAM,
  presented frames and local-to-host bytes.
- Check mode live (boot, movies, gameplay, pause menu): 8,400 compares, 0 mismatches; 5 padding-only state differences
  at boot (named field by field in the second run).
- Speed, game-thread busy time per frame (thread off / on, same save and route): save room 55 / 41 ms (15 / 20 FPS),
  cave corridor 107 / 95 ms (8.8 / 10.0 FPS), beach 163 / 134 ms (6.0 / 7.0 FPS). The game thread is now about 86% VU1
  interpreter; the GS thread works about a quarter of the time.

## The changes

| File | Change |
|---|---|
| `include/runtime/gs/er141_gs_thread.h`, `src/lib/gs/er141_gs_thread.cpp` (new) | The ring (32 MiB, 16-byte records, a wrap filler at the end) and the worker thread: `begin` / `commit` for producers (serialised by the caller), `waitConsumed` / `drain` for any thread; MXCSR and VBlank-tick records; spin, then sleep on a condition variable; counters |
| `gs/gs_frontend.cpp`, `gs_frontend.h` | Every backend call goes through `be*` helpers (queue, or call directly when the thread is off); readbacks drain; the latch queues its snapshot; the GS thread's executor `er141Exec`; start / stop (`init`, destructor, `setRasterBackend`); check mode (`er141CompareBackendStates` compares the state field by field); `er141Drain`, `er141Mode`, `er141Report` |
| `gs/gs_backend.h` | Virtual `SupportsWorkerThread`, `PredictClearFramebuffer`, `PresentFromSnapshot` (defaults: not supported) |
| `gs/gs_cpu_backend.cpp`, `.h` | Implements them: `ClearFramebufferWrites` (the context test, now also used by `ClearFramebuffer` itself); `Present` split into `SnapshotVram` + `PresentFromSnapshot` (same operations) |
| `CMakeLists.txt` | `er141_gs_thread.cpp` in `ps2_runtime` |
| `tools/er142_gs_replay.cpp` | Drains the GS thread before stopping each replay's clock; prints a SHA-256 over all presented-frame digests per replay and the GS thread mode |

## To reproduce

1. Apply patches 1 to 16 in the order of `patches/README.md`, then `er141_gs_thread.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -u` with CRLF lines, like patches 12 and 14 to 16). SHA-1 b333b091... (revised by ER-231; ER-141's own was c0257c92). Checked:
   applies to copies of the after-16 files giving `game_build`'s files byte for byte, and reverse-applies on `game_build`.
2. Build with `tools/recomp/build_game.bat` (the frontend header is included by `ps2_runtime.h`, so every generated
   file recompiles once) and the replay tool with `tools/recomp/build_gs_replay.bat`. ER-142 captures stay valid (no
   GS struct changed).
