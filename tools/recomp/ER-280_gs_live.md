# ER-280 local change to PS2Recomp: the Hardware GS renderer on the GS thread in the live game (description only)

This file describes, in our own words, the thirty-second local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-280 on Wed 2 Dec 2026: ER-144's build card e (design `docs/gs_compute_design.md` 5.4, 6.1 step
7) for the exact compute-shader GS renderer. The diff is `patches/er280_gs_live.patch` (working copy
`C:\rs\recomp\patches\er280_gs_live.patch`; SHA-1 in `patches/README.md`); it applies after patch 31. Kind: **EX
option** inside the Hardware renderer (`PS2X_GS_RENDERER=hardware`), which is itself off by default. Inside it the
early submission is the default and `PS2X_GS_HW_SUBMIT=sync` keeps patch 29's behaviour. Software is unchanged and
stays the default. Findings, proofs and the live runs: `docs/recomp_spike.md` section 41.

No third-party code is added.

## What it changes

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | early submission (below); the presenter's page snapshot finished on the presenter's thread; the Software fallback on a lost device; the forced self-test refusal (diagnostic); host-time counters (diagnostic); the `[er280]` lines |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | the readback buffer 72 -> 76 MiB (a 4 MiB presenter area at 72 MiB); the command-buffer ring 4 -> 16; lost-device tracking (`lost()`, `lostWhere()`), the forced loss (diagnostic), `done()` (a non-blocking timeline test), the wait-time and ring counters |

No shader changes: every SPIR-V module is the same as patch 31's.

## Proofs (spike 41)

- **Replay matrix:** 841 replays on the final build, Hardware 377 of 377 pairs equal to Software; the sync, SF and
  serial-CLUT paths 29 of 29 each; check mode 0 of 232.
- **Live check mode** (`PS2X_GS_THREAD=check`): HF, SF and serial CLUT from boot through the NEWGAME cutscene, and HF
  gameplay in the cave corridor; 44,397 presented frames, 55,200 memory and state compares and 10,803 readbacks, 0
  mismatches.
- **Cross replays:** the 5 live Hardware captures reach their live results through Software and Hardware.
- **Fallback:** a forced loss, live and in replays; a forced self-test refusal.
- **Not reachable live in Hardware:** the memory-card slot list and pause Options (ER-304's one-thread path: seconds
  per frame).

## Switches (Unofficial names)

| Variable | Values | What |
|---|---|---|
| `PS2X_GS_HW_SUBMIT` | unset or `early` (default), `sync` | `early`: passes close at FINISH and the recorded work is submitted then, after every 2,000 primitives closed into passes, and at every presenter snapshot; the presenter's snapshot is waited for on the presenter's thread. `sync`: patch 29's behaviour (passes close only at sync points; the snapshot waits for the GPU on the GS thread) |
| `PS2X_GS_HW_FORCE_LOST` | N (diagnostic) | the N-th submission after the start-up self-test is not sent and counts as `VK_ERROR_DEVICE_LOST`, to prove the fallback without a real GPU reset |
| `PS2X_GS_HW_FORCE_SELFTEST_FAIL` | `1` (diagnostic) | flips the lowest bit of the GPU's result for soft-float self-test case 0, so the start-up self-test finds a real difference and the Hardware renderer refuses to start |
| `PS2X_GS_HW_HOSTTIME` | `1` (diagnostic) | the backend's host time by kind (exclusive), with the part spent blocked on the GPU, at exit (`[er280] host time` line) |

## Why each change leaves the results as they were

- **Early submission.** One queue, and every dispatch, copy and fill starts with a full memory barrier whose scope
  covers everything submitted before it, so when a command buffer is submitted changes when the GPU runs it, never
  what it reads. Closing a pass at FINISH only adds a pass break; design 5.1: a pass break can only split work, the
  page tracker's rules hold for each part.
- **The presenter snapshot.** The page copies are recorded at the same point of the command stream as before (the
  ring command of the latch), into a readback area nothing else writes; the presenter waits for that submission's
  timeline value and copies the marked pages out. A snapshot not yet finished when the next one is recorded is
  finished first (the frontend never leaves one: it finishes each before the next latch).
- **Ring depth.** Only how far the GS thread may run ahead of the GPU.
- **Fallback.** Only after a lost device, where exactness is already gone; the log line says how much was lost.

## The Software fallback

Once `VK_ERROR_DEVICE_LOST` is seen (a submit, a wait, or `PS2X_GS_HW_FORCE_LOST`), nothing more goes to the GPU and
waits return at once. At the next backend call a `GSCpuBackend` (Software, as the default renderer) takes over the
frontend's local memory as the host has it, the CLUT and the texture page cache record as the draw engine last had
them, the transfer state, and the local-to-host bytes (or, if they were still on the GPU, packs them again from the
host's memory). Every later call goes to it. One line:
`[er280] Hardware renderer: VK_ERROR_DEVICE_LOST in <call>: falling back to Software from here (renderer: software); N
of 512 pages of GS local memory had GPU writes not yet read back and are stale on the host; CLUT ...`. A self-test
refusal at start was already handled by patch 27 (Software runs, `[er277] renderer: software (...)`).
