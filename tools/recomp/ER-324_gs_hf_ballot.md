# ER-324 local change to PS2Recomp: the HF tile raster walks its list a subgroup-width at a time (description only)

This file describes, in our own words, the thirty-seventh local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-324 on Fri 4 Dec 2026: ER-305's follow-up 2 for the exact compute-shader GS renderer designed
in `docs/gs_compute_design.md` (section 5.2). The diff is `patches/er324_gs_hf_ballot.patch` (working copy
`C:\rs\recomp\patches\er324_gs_hf_ballot.patch`; SHA-1 in `patches/README.md`); it applies after patch 36.
Kind: **inside the Hardware renderer** (`PS2X_GS_RENDERER=hardware`, a player setting of the port since LuciDin's
ruling of Fri 4 Dec 2026; Software stays the default). Inside it the new raster is the default;
`PS2X_GS_HW_HFRASTER=old` keeps patch 30's. Software is unchanged. Findings and proofs: `docs/recomp_spike.md`
section 47.

No third-party code is added.

## Why

The hardware-float (HF) tile raster (patch 30, `gs_tile_hf.glsl`) was the gameplay GPU bound: 167 of 240 ms over
ER-305's 25 gameplay / cutscene / in-game menu captures. Every invocation of a tile's workgroup reads every entry of
the tile's list (the primitive and its box) and tests its own pixel. Measured here (spike 47.1): in gameplay only about
7 % of the subgroup-entries hold a pixel of the subgroup, the serial walk is about a quarter of the raster's time, and
the shader sits at the compiler's 128-register cap (every change that adds state spills to shared memory and is slower).

## What it changes

| File | What |
|---|---|
| `shaders/gs/gs_tile_hf2.glsl` (new) | ER-281's HF tile raster with a new walk: a subgroup reads its tile's list a subgroup-width at a time (lane k: entry j0 + k, its primitive and box), tests each box against the rectangle of the subgroup's own pixels (`subgroupMin` / `subgroupMax` of x and y), and with a ballot runs ER-281's per-entry body, unchanged, for the entries that meet it, lowest first, the primitive and box taken from the lane that read them (`subgroupShuffle`) |
| `shaders/gs/gs_tile_hf2_rte.comp`, `gs_tile_hf2_rtz.comp` (new) | the two rounding-mode wrappers, as patch 30's (plus the ballot and shuffle extensions) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | pipelines `gs_tile_hf2_rte` / `_rtz`; the HF tile dispatch's workgroups per tile come from the module's own LocalSize (`tileHfGroups`: 256 -> 4, 128 -> 8, 64 -> 16; any other size refuses the pipeline); diagnostics (off by default) `PS2X_GS_HW_SPVDIR=<dir>` (a module from `<dir>\<name>.spv`, logged) and `PS2X_GS_HW_SPVDIR_LATE=1` (applied only after the start-up self-test: timing parts of a shader, negative controls); **the command profile's first window** (`PS2X_GS_HW_CMDPROF_EVERY`) starts after the start-up self-test and counts the GS thread's waits on one thread (it started during the self-test on the creating thread, whose wait counter then gave a wrapped figure) |
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | `PS2X_GS_HW_HFRASTER` (unset = `gs_tile_hf2`, `old` = `gs_tile_hf`); the `[er324] HF tile raster` start-up line with the effective workgroups per tile; the late overrides called after the self-test |
| `CMakeLists.txt` | the two shaders and the new include |

## Why it is exact

An entry whose box misses the subgroup's rectangle misses every pixel of the subgroup, so in patch 30's walk every
invocation of the subgroup skips it: nothing drawn, nothing deferred, the subgroup's key 0 (no atomicMax). Every other
entry runs patch 30's body, unchanged, and for each pixel in the same order (the ballot's bits lowest first, chunks in
order). The subgroup operations are in uniform control flow (the ballot and its bit loop are the same for the whole
subgroup); any subgroup size works (uvec4 ballot). The workgroup and its pixel layout are patch 30's, so the deferred
list and `gs_tile_defer.comp` are unchanged. The 18 earlier shaders' SPIR-V is byte-identical.

## How to check it

- `PS2X_GS_RENDERER=hardware PS2X_GS_HW_ARITH=hf`: the start-up log says `[er324] HF tile raster: gs_tile_hf2 (ballot
  walk of the list), workgroups per tile 4/4`; `PS2X_GS_HW_HFRASTER=old` gives `gs_tile_hf (ER-281's walk)`.
- The replay matrix, the fuzzer and the negative controls: `docs/recomp_spike.md` 47 (scripts in `C:\rs\recomp\work_er324\scripts`).

Unofficial labels: `PS2X_GS_HW_HFRASTER`, `PS2X_GS_HW_SPVDIR`, `PS2X_GS_HW_SPVDIR_LATE`, ballot walk, the `[er324]` lines.
