# ER-313 local change to PS2Recomp: CLUT loads in parallel in the Hardware GS renderer (description only)

This file describes, in our own words, the thirty-first local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-313 on Wed 2 Dec 2026: ER-281's follow-up 1 for the exact compute-shader GS renderer designed
in `docs/gs_compute_design.md` (sections 3.6 and 4.5). The diff is `patches/er313_gs_clut_parallel.patch` (working copy
`C:\rs\recomp\patches\er313_gs_clut_parallel.patch`; SHA-1 in `patches/README.md`); it applies after patch 30. Kind:
**EX option** inside the Hardware renderer (`PS2X_GS_RENDERER=hardware`), which is itself off by default. Inside it the
parallel CLUT load is the default and `PS2X_GS_HW_CLUT=serial` keeps patch 27's one-invocation load. Software is
unchanged and stays the default. Findings and proofs: `docs/recomp_spike.md` section 40.

No third-party code is added.

## What it changes

| File | What |
|---|---|
| `shaders/gs/gs_clut_par.comp` (new) | one CLUT load as one workgroup of 256 invocations (below) |
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | `PS2X_GS_HW_CLUT`; `LoadClut` dispatches `gs_clut_par` (one workgroup) or patch 27's `gs_clut`; four GPU counters (`kClutStatWord`) printed as the `[er313] CLUT loads (parallel)` line; self-test part (c) five more steps |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | the `gs_clut_par` pipeline |
| `ps2xRuntime/CMakeLists.txt` | the shader |
| `tools/er276_gs_fuzz.cpp` | `--clut` (CLUT-heavy runs with stale CLUT leads); without it every seed's random stream is unchanged |

Patch 27's `gs_clut.comp` is unchanged, and all 17 earlier shaders compile to byte-identical SPIR-V.

## Why the parallel load gives the reference's result

The reference (`GSCpuBackend::LoadClutUnlocked`, the kernel's `gsk_clutLoad`) reads the entries one by one in entry
order through the texture page cache, then stores each into the CLUT. Let P0 be the cached page and k the first entry
whose read is on another page. Entries before k return the cache's copy. The read of entry k misses and copies its
page. A CLUT load writes no local memory, so every later read returns local memory as it is now, including a return to
P0 (another miss, another copy of the same bytes). After the load the cache holds the page of the last entry's read
with a copy of local memory. If no read missed, P0 and its copy stay. If the cache holds no page, entry 0 already
misses. This is design 4.5's rule, applied to CLUT entries.

`gs_clut_par.comp` does exactly that:
1. Invocation t takes entry `first + t`. `first` is 0, or CSA x 16 for the CSM1 32-bit 8-bit-texture case, as
   `gsk_clutLoad` has it; a load has at most 256 entries. Each invocation computes the entry's read address with the
   kernel's own `gsk_bits` / `gsk_maskAddr`. The smallest entry whose page differs from the record's page is k, found
   with an `atomicMin` in shared memory. The invocation of the last entry notes that entry's page.
2. The new CLUT version starts in shared memory as a copy of slot src. Entries below k read the record's copy and
   the others read local memory; `gsk_extract` and the 16-bit split then work as in `gsk_clutLoad`. No two entries of
   one load store the same index, so the order of the stores does not matter.
3. After a barrier with a buffer memory barrier (every read of the record is done), the version goes to slot dst.
   If any read missed (k exists), the 256 invocations copy the last entry's page (2,048 words) into the record and
   set its page base.

Per load the GPU time is 0.007 ms, against 0.17 ms for patch 27's single invocation (`PS2X_GS_HW_TIMING`).

## Counters and the start-up self-test

`scratch[kClutStatWord + 0..3]` hold the loads, the entry reads served from the record's copy, how many of those differ
from local memory (stale), and the loads with no miss. They are printed at exit: `[er313] CLUT loads (parallel): ...`.
ER-276's count mode predicted 0 stale CLUT entry reads for the title capture, and ER-279 could not compare that
(spike 38.5). The counter confirms it: 512 reads from the record's copy, 0 stale.

Self-test part (c) (the non-draw commands against Software) gains five steps, now 61:
- a T4 load that sets the record to page 100;
- an upload onto page 100, so the record goes stale;
- a T8 CSM2 load whose 256-entry row crosses pages 100-103: entries 0-63 come from the stale copy and the rest from
  memory;
- an upload onto page 103;
- a load that starts on page 102 and comes back to the stale page 103, which must read memory, not the copy.

The self-test runs whichever CLUT path is chosen.

## Switches

- `PS2X_GS_HW_CLUT` (Unofficial; only with `PS2X_GS_RENDERER=hardware`): unset or `parallel` uses `gs_clut_par.comp`;
  `serial` uses patch 27's `gs_clut.comp`. Both give the same results (replay matrix, spike 40).
- Fuzzer `--clut`: about 40 % of the steps are CLUT loads, most on eight CLUT pages (100-107), half of those CSM2 rows
  over several pages. Uploads go onto those pages, and 40 % of the loads repeat the last one's place as T4 or T8;
  half of those are preceded in the same step by a T4 load there and an upload onto it. The result is stale CLUT
  leads that leave the page, and misses that come back to it.

## Not in this change

The per-pass fixed costs (ER-305), the three menu captures' one-thread primitive (ER-304), the host side of the
replay time and the live proof (ER-280).
