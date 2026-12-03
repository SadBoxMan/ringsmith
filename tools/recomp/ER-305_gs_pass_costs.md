# ER-305 local change to PS2Recomp: fewer passes and fewer per-pass commands in the Hardware GS renderer (description only)

This file describes, in our own words, the thirty-fourth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-305 on Thu 3 Dec 2026: ER-279's follow-up 3 for the exact compute-shader GS renderer designed
in `docs/gs_compute_design.md` (sections 4.5 and 5.1-5.2). The diff is `patches/er305_gs_pass_costs.patch` (working
copy `C:\rs\recomp\patches\er305_gs_pass_costs.patch`; SHA-1 in `patches/README.md`); it applies after patch 33.
Kind: **EX option** inside the Hardware renderer (`PS2X_GS_RENDERER=hardware`), which is itself off by default.
Inside it the changes are the default; `PS2X_GS_HW_RECSET=old` keeps the old record tracking. Software is unchanged
and stays the default. Findings and proofs: `docs/recomp_spike.md` section 43.

No third-party code is added.

## Why

With the hardware-float raster (patch 30) and parallel CLUT loads (patch 31), a gameplay or cutscene capture costs
5-22 ms of GPU time, and it was split into 16-131 passes. Two causes made most of those passes: the page cache record
was almost always "maybe stale" (the host's tracking only grew until a TEXFLUSH), so nearly every pass ran the stale
check and every CLUT load inside such a pass closed it ("cache order", 17-74 per capture); and the 128-boxes-per-block
bound, sized for the soft-float pixel, closed the rest ("budget", 12-86). A new per-command GPU profile showed what
each pass costs.

## What it changes

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | **The record's stale set** (`m_recStale`): the pages the page cache record can be on while stale. A write adds the written pages the record may be on; a CLUT load narrows the record's possible pages to its own pages and the stale set to those of them it held; a primitive or CLUT load may meet a stale record only if its pages meet the stale set (before: any page the record may be on, once any of them had been written). `PS2X_GS_HW_RECSET=old` keeps the old test. **Hardware-float passes** may hold 256 primitive boxes on an 8 x 8 block (soft-float passes keep 128); the HF raster dispatch gets its own estimate (0.1 ms per primitive-pixel), the soft-float `gs_tile_defer` dispatch keeps the soft-float bound with its throughput share held so that one dispatch stays within the 300 ms submission budget, and each of the two goes into a submission of its own when it would carry the pending work past the budget. **Keys in the blob copy**: the per-primitive last-read and lead keys now follow the pass blob in the same staging copy (two fill commands per pass gone). Diagnostics: `PS2X_GS_HW_BLOCKCAP_HF`; `PS2X_GS_HW_BLOCKCAP(_HF)` up to 4,096 in a CPU-only dry run |
| `tools/er276_gs_fuzz.cpp` | `--stack N`: runs of triangles and sprites on one held target with a tiny scissor, one Z test and one MXCSR (a quarter FTZ / DAZ), tile-path formats, small textures from the shared slots: deep per-block lists and soft-float redraws over them (every other mode's stream unchanged) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | `VkHost::reserve` (submit first when a command would carry the pending estimate past the budget); the diagnostic `PS2X_GS_HW_CMDPROF=1`: a timestamp after every command of the normal stream in a query pool of its own, summed per kind at exit (`[er305] profile` lines) |

No shader changes (every SPIR-V module as patch 33's).

## Why it leaves the results as they were

- **Stale set.** Inside the reference, a read returns the cache's copy only while the cached page is the record's
  page and nothing has missed; the copy differs from memory only if that page was written after the copy was taken.
  So the record can be stale only on a page that was written while the record could be on it, which is exactly what
  the stale set collects. A CLUT load reads every one of its entries (16 or 256; the CLD skip and invalid formats
  return before the event), so afterwards the record is on its last entry's page (a miss) or still on P0, which is
  then the page of every entry; it is stale only if nothing missed and P0 was stale. A primitive whose pages miss the
  stale set therefore never reads stale bytes, and needs no stale lead; and a CLUT load recorded inside a pass (it runs
  before the pass's raster) gives the same entries and the same record as at its own point of the stream whenever its
  pages miss the stale set: the pages the GPU's record could still be stale on are in the stale set at that point
  (spike 43.2 has the induction).
- **Block cap and estimates.** The cap is a work bound, not a correctness rule: a pass break only splits work
  (design 5.1). Estimates and submissions change when work runs, never what or in which order (one queue, a full
  barrier before every command).
- **Keys.** The same values reach the same shaders at other words of the same buffer, through push constants they
  already took.

## Proofs (spike 43)

- **Dry runs** of all 34 captures before each GPU run: `PS2X_GS_HW_RECSET=old` gives patch 33's passes exactly; the
  worst submission estimate falls from 429.5 to 305.0 ms; the worst single dispatch estimate is 280 ms (the soft-float
  defer bound), about 7x under the 2 s reset.
- **Replay matrix**: 34 captures, 1,020 replays: Hardware 442 of 442 pairs equal to Software; `PS2X_GS_HW_RECSET=old`, the sync submission, the SF raster and the serial CLUT loads 34 of 34 each; check mode 0 mismatches in 272; Software and Hardware 442 of 442 equal to ER-304's matrix.
- **Fuzzer** `--hw --xfer`, HF and SF: 19 runs, 526,000 steps, 348,471 primitives, 0 differences: ER-313's campaign shape (420,000 steps, 181,594 stale CLUT entry reads, one run with the old tracking) and the new `--stack` (106,000 steps: blocks of 140-201 boxes in hardware-float passes, 9.4 M pixel-primitive pairs redrawn in soft float after a deferral; worst `gs_tile_defer` 50.8 ms against 201.9 ms estimated).
- **Negative controls** (a separate build tree): the stale set's write rule dropped (caught by the start-up self-test,
  the title capture and the fuzzer), a wrong narrowing at CLUT loads (caught by the fuzzer), the lead keys zeroed
  (caught by the self-test and the title capture).
- **Speed** (GPU busy, timestamps): 25 gameplay / cutscene / in-game menu captures 324.3 -> 239.7 ms in all (-26%),
  passes 1,785 -> 570; cutscenes 17-22 -> 11.6-16.4 ms per capture. Movies, logo and the three menus are unchanged
  (upload-bound).

## Switches (Unofficial names)

| Variable | Values | What |
|---|---|---|
| `PS2X_GS_HW_RECSET` | unset (default), `old` | default: the stale set; `old`: patches 28-33's record tracking |
| `PS2X_GS_HW_BLOCKCAP_HF` | 1-256 (diagnostic; up to 4,096 in a dry run) | the most primitive boxes on one 8 x 8 block of a hardware-float pass (default 256) |
| `PS2X_GS_HW_BLOCKCAP` | 1-128 (diagnostic, patch 29; now up to 4,096 in a dry run) | the same for soft-float passes |
| `PS2X_GS_HW_CMDPROF` | `1` (diagnostic) | a timestamp after every command; `[er305] command profile` / `profile <kind>` lines at exit |
