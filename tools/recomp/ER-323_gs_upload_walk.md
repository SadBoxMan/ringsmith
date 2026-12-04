# ER-323 local change to PS2Recomp: uploads the rectangle rule cannot prove run in parallel (description only)

This file describes, in our own words, the thirty-fifth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-323 on Thu 3 Dec 2026: ER-305's follow-up 1 for the exact compute-shader GS renderer designed
in `docs/gs_compute_design.md` (section 3.3). The diff is `patches/er323_gs_upload_walk.patch` (working copy
`C:\rs\recomp\patches\er323_gs_upload_walk.patch`; SHA-1 in `patches/README.md`); it applies after patch 34.
Kind: **EX option** inside the Hardware renderer (`PS2X_GS_RENDERER=hardware`), which is itself off by default.
Inside it the change is the default; `PS2X_GS_HW_UPLOAD=ordered` keeps patch 27's ordered path. Software is unchanged
and stays the default. Findings and proofs: `docs/recomp_spike.md` section 45.

No third-party code is added.

## Why

Live (ER-315), every 2D menu dropped in Hardware: the memory-card slot list 60 -> 13 FPS, the pause menus 11-40,
pause Options 19. A live per-command profile (this card's run R1) showed the GPU 99.8% busy there, about nine tenths
of it in ER-277's one-invocation ordered upload path, and the GS thread waiting on the GPU for about 1.9 of every 2 s.
An upload runs one pixel per invocation only when the host proves its pixels pairwise disjoint with a rectangle rule
(every pixel's x / page width below the buffer's pages per row, page span within 4 MiB). The menus' uploads are T8
images with buffer width 1: pages per row = 64 / 128 = 0, so the rule fails for all of them, although none of their
pixels share a byte.

## What it changes

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | **The slot walk** (`uploadWalk`): for an upload call the rectangle rule cannot prove, the host computes each pixel's slot with the shared kernel's own addressing (`gsk_bits` / `gsk_maskAddr`, as the shader's `er277_writePixel`: the masked byte address and, for the 4-bit formats, the nibble), in reverse pixel order, against a bitmap of the 8 M possible slots; a pixel whose slot a later pixel of the same call writes is marked skipped. The call then runs one pixel per invocation (`uploadRun` path 2), with the skip mask staged beside each run's bytes when any pixel is skipped. `PS2X_GS_HW_UPLOAD=ordered` keeps patch 27's ordered path. Start-up self-test part (c): four more uploads wider than their buffer or taller than its page rows (CT32, CT16, T4, T4HL, in pieces). Counters: an `[er323] uploads` line at exit, an `[er323] self-test uploads` line; diagnostic `PS2X_GS_HW_UPLOADLOG=1` (one line per walked upload) |
| `shaders/gs/gs_upload.comp` | two push constants (`maskOff`, `masked`): a set mask bit skips that pixel (for T4 / T4HL / T4HH each nibble of a byte has its own bit) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | the command profile counts uploads by the ordered and the walked path as kinds of their own (`gs_upload (ordered)`, `gs_upload (walked)`); diagnostic `PS2X_GS_HW_CMDPROF_EVERY=<s>` (with `PS2X_GS_HW_CMDPROF=1`): a profile window every `<s>` seconds of wall time (finished command buffers only, no wait), with the GPU's busy share, the GS thread's wait for the GPU and the backend's counters (`[er323] window` lines), so a live run, which ends by a kill, can be profiled |

## Why it leaves the results as they were

- One upload call writes one pixel format. In that format every pixel's write changes exactly one slot (32-bit
  formats a whole word, 24-bit its low three bytes, 16-bit an aligned half word, 8-bit a byte, 4-bit a nibble,
  T8H / T4HL / T4HH a fixed byte / nibble of a word), and two slots are either equal or share no bit. The walk uses
  the same addressing function the shader writes with, so two pixels change the same bits exactly when the walk gives
  them the same slot.
- The reference writes the call's pixels in index order, so each slot ends with the value of the last pixel that
  writes it, whatever the earlier ones wrote. The walk keeps exactly that pixel per slot. The pixels it keeps have
  pairwise distinct slots, so they can run in any order; every write changes only its own bits (atomic AND / OR), so
  writes to other slots of the same word do not interfere. Nothing reads local memory inside the command (a full
  barrier before and after it).
- The page tracker, the transfer state and everything else the call leaves are computed as before; only how the GPU
  writes the call's pixels changes.

## Proofs (spike 45)

- **Dry runs** (CPU only) of all 36 captures before the first GPU run: worst submission estimate at most 305.0 ms on
  every capture; with `PS2X_GS_HW_UPLOAD=ordered` the dry runs equal patch 34's exactly. Every walked upload in the
  captures is T8 with buffer width 1, and none of them skips a pixel.
- **Replay matrix**: 36 captures, 1,116 replays: Hardware 468 of 468 pairs equal to Software; the ordered upload path,
  the old record tracking, the sync submission, the SF raster and the serial CLUT loads 36 of 36 each; check mode 0
  mismatches in 288; Software and Hardware 442 of 442 equal to ER-315's matrix.
- **Fuzzer** `--hw --xfer`, HF and SF, both CLUT modes, one run on the ordered path: 10 runs, 290,000 steps, 162,640
  primitives, 43,877 transfers / clears / writes, 0 differences; 7,512 walked uploads (15.9 M pixels), 469 of them
  with overwritten pixels (1.5 M pixels skipped).
- **Negative controls** (a separate build tree): the skip mask dropped and the walk keeping the first write instead of
  the last: the start-up self-test refuses both (Hardware does not start); planted only after the self-test, the
  fuzzer catches both (steps 244 and 79).
- **Live** (LuciDin drove, run tables): the profile before the change (GPU 99.8% busy in the menus, about nine tenths
  of it ordered uploads); after it the slot list, the pause menus and Options at 60 FPS (Software 54-60); a check-mode
  pass over the slot list, gameplay, the pause menus, Status Detail and Options: 5,400 compares, 0 mismatches.
- **Speed** (replay, GPU per replay): pause Options 78.4 -> 7.6 ms, the live slot-list capture 72.3 -> 9.3, ER-142
  menu 2 42.0 -> 8.9, the memory-card load 16.0 -> 2.7. The movies and the logo are unchanged (their uploads were
  already proven by the rectangle rule).

## Switches (Unofficial names)

| Variable | Values | What |
|---|---|---|
| `PS2X_GS_HW_UPLOAD` | unset (default), `ordered` | default: the slot walk; `ordered`: patch 27's one-invocation path for uploads the rectangle rule cannot prove |
| `PS2X_GS_HW_UPLOADLOG` | `1` (diagnostic) | one `[er323] upload` line per walked upload (format, buffer, rectangle, pixels, skipped) |
| `PS2X_GS_HW_CMDPROF_EVERY` | seconds (diagnostic, with `PS2X_GS_HW_CMDPROF=1`) | `[er323] window` lines every so many seconds: GPU busy, the GS thread's wait for the GPU, per-kind GPU ms, the backend's counters |

## Scripts (outside git, `C:\rs\recomp\`)

| Script | What |
|---|---|
| `scripts\er323_run.ps1` | `er315_run.ps1` with logs in `work_er323\logs\live`, plus `-CmdProfEvery <s>` and `-Upload ordered` |
| `work_er323\scripts\timeline.py` | a live run's stderr as one line per second: ER-272's counters beside the latest profile window |
| `work_er323\scripts\menus.sh` | the six walked-upload captures in Software, Hardware with the walk and with the ordered path |
| `work_er323\scripts\matrix.sh`, `agg.py`, `fuzz_campaign.sh`, `timing.sh`, `dry_all.sh` | ER-305's, plus the `hwup` (ordered path) variant and the `[er323]` counters |
| `work_er323\scripts\plant.py`, `build_neg.bat` | the negative controls in `game_build\out\neg` |
| `work_er323\scripts\make_patch.sh` | builds this patch and checks it applies forward and in reverse |
