# ER-304 local change to PS2Recomp: Z pages only when Z is used, in the Hardware GS renderer (description only)

This file describes, in our own words, the thirty-third local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-304 on Thu 3 Dec 2026: ER-279's follow-up 2 for the exact compute-shader GS renderer designed
in `docs/gs_compute_design.md` (section 5.3, the page tracker). The diff is `patches/er304_gs_zpages.patch` (working
copy `C:\rs\recomp\patches\er304_gs_zpages.patch`; SHA-1 in `patches/README.md`); it applies after patch 32. Kind:
**EX option** inside the Hardware renderer (`PS2X_GS_RENDERER=hardware`), which is itself off by default. Inside it
the new rule is the default and `PS2X_GS_HW_ZPAGES=zte` keeps patches 29-32's rule. Software is unchanged and stays
the default. Findings and proofs: `docs/recomp_spike.md` section 42.

No third-party code is added.

## Why

Three menu captures (the memory-card slot list after CONTINUE, pause Options, ER-142 menu 2) took 3.5-4.8 s per
replay in Hardware, and live the slot list stalled (ER-280's run L1). Each holds one full-screen (640 x 224) sprite
that the tile path refused: its texture (TBP 4480, CT32, TBW 10) is the area of its own Z buffer (ZBP 4480, Z32), so
its texture pages met its Z pages ("feedback"), and ER-278's per-primitive path drew it on one GPU thread in 560
dispatches. That sprite has ZTE = 1 with ZTST = ALWAYS and ZMSK = 1, and so does every other primitive of those
screens: the kernel reads and writes no Z byte for them, but the page sets counted the Z rectangle whenever ZTE was
set.

## What it changes

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | `submitTile` (the pass admission) counts a primitive's Z pages only when the kernel touches Z: ZTST GEQUAL / GREATER (Z read) or ZTE with ZMSK 0 (Z written), the same `zUsed` that already chose the pass's Z key; the pass's Z page span likewise. `PS2X_GS_HW_ZPAGES=zte` keeps the old rule. Counters (`[er304]` line: tile primitives with ZTE set and Z unused, and of them those whose texture pages meet their Z area); a detail line under `PS2X_GS_HW_PASSLOG` naming the check that sends a primitive to the per-primitive path, with its registers and page counts |
| `tools/er276_gs_fuzz.cpp` | `--zread`: textures on the primitive's own Z buffer (most with Z unused, as the menus), and frames on their own Z buffer with Z only read (a frame / Z alias the page sets must still refuse) |

No shader changes. ER-278's per-primitive path (`recordDraw`, used for lines, points and refused primitives) keeps
counting Z pages whenever ZTE is set (conservative; nothing in the captures needs it).

## Why it leaves the results as they were

`gsk_pixel` (the shared kernel, `gs_exact_kernel.h`) reads the Z buffer only in the ZTST GEQUAL and GREATER compares
(`ztest` is ALWAYS when ZTE = 0) and writes it only when ZTE is set and ZMSK is 0. Z bytes are not read through the
texture page cache. So a primitive with Z unused touches no byte of its Z rectangle, and leaving those pages out of
its page sets removes only pages it never reads or writes: pixel ownership, feedback, RAW / WAR and the pass's alias
rules then hold on the bytes it really touches. A pass's Z key was already the Z buffer only when Z is used, so a
pass never mixes primitives with Z used and unused.

## Proofs (spike 42)

- **Replay matrix** (34 captures, ER-280's five live ones included): 986 replays, Hardware 442 of 442 pairs equal to
  Software; ER-279's sync submission, the SF raster and the serial CLUT loads 34 of 34 each; check mode 0 mismatches
  in 272; Software and Hardware 377 of 377 equal to ER-280's matrix on its 29 captures.
- **Fuzzer** `--hw --xfer`, HF and SF, 12 runs (10 with `--zread`): 370,000 steps, 278,639 primitives, 0
  differences; 10,126 tile primitives drawn with their texture on their unused Z area.
- **Negative controls** (a separate build tree): Z pages never counted; counted only for a Z read; counted only for a
  Z write: each caught by the fuzzer (the last only with `--zread`'s frame / Z alias case).
- **Speed**: memory-card load 3,508 -> 20 ms per replay, pause Options 4,542 -> 81 ms, ER-142 menu 2 4,726 -> 53 ms
  (Software 11 / 14 / 22 ms; spike 42.6).

## Switches (Unofficial names)

| Variable | Values | What |
|---|---|---|
| `PS2X_GS_HW_ZPAGES` | unset (default), `zte` | default: a primitive's Z pages count only when Z is read (ZTST GEQUAL / GREATER) or written (ZTE with ZMSK 0); `zte`: whenever ZTE is set (patches 29-32) |
| `PS2X_GS_HW_PASSLOG` | `1` (diagnostic, patch 29) | now also prints an `[er304] refused:` line for each primitive the pass path refuses |
