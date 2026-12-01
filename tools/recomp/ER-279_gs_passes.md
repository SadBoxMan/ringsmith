# ER-279 local change to PS2Recomp: passes, 32 x 32 tiles, the page tracker and the pass-level page cache (description only)

This file describes, in our own words, the twenty-ninth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-279 on Tue 1 Dec 2026: the fourth build card (ER-144d) of the exact compute-shader GS renderer
designed in `docs/gs_compute_design.md` (sections 4.5, 5.1-5.3). The diff is `patches/er279_gs_passes.patch` (working
copy `C:\rs\recomp\patches\er279_gs_passes.patch`; SHA-1 in `patches/README.md`); it applies after patch 28. Kind: **EX
option, off by default** (it only changes the Hardware renderer, `PS2X_GS_RENDERER=hardware`, which is itself off by
default). Software is unchanged and stays the default. Findings and proofs: `docs/recomp_spike.md` section 38.

No third-party code is added (the Vulkan host, volk, Vulkan-Headers and glslang are patch 27's).

## What it changes

| File | What |
|---|---|
| `shaders/gs/gs_tile.comp` (new) | the tile raster of one pass: one workgroup per 16 x 16 quarter of a 32 x 32 tile, one invocation per pixel; it runs the tile's list of primitives in GS order and, for each whose box holds the pixel, the shared kernel's per-pixel function (`gsk_triPixel` / `gsk_sprPixel` with the row factors of its row, as ER-278's parallel path); frame / Z accesses atomic; per primitive the key of its last texel read (one `atomicMax` per subgroup) |
| `shaders/gs/gs_lead.comp` (new) | the stale-lead finder: when the GPU check found the page cache record stale, it follows the read addresses of the pass's textured primitives (the kernel with nothing written) and finds the first read, in GS order, whose page is not the record's page |
| `shaders/gs/gs_pass_aux.comp` (new) | the record around a pass: mode 0 before the raster (is the record stale for this pass: its page in the pass's texture page set and its copy different from local memory), mode 1 after it (the record becomes the page of the pass's last read with a copy of local memory, or stays) |
| `shaders/gs/gs_common.glsl` | binding 7 (the pass buffer); the texel hooks `ER279_TILE` (local memory, or the record's copy for the reads of the stale lead, with counters) and `ER279_DRY` (the finder: addresses only, `gsk_store` writes nothing); the pass-buffer record loaders |
| `shaders/gs/gs_clear.comp`, `gs_copy.comp`, `gs_upload.comp` | the one-invocation (ordered) path runs an item range per dispatch, so the host bounds every dispatch |
| `src/lib/gs/gpu/gs_exact_kernel.h` | `GSK_DRY_NO_PIXEL`: `gsk_pixel` returns at once (defined only by `gs_lead.comp`) |
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | the passes (`submitTile`, `flushPass`, `passWrites`, `passEvent`), the page tracker (R / W page sets per pass), host binning into 32 x 32 tiles and 8 x 8 blocks, the stale-lead candidates, the sprite texture page sets narrowed to the sampled coordinates, the next page counted only for unaligned block bases (checked against the page tables at start), ER-277's ordered transfers in ranges, counters, self-test part (e) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | the pass buffer (32 MiB, binding 7), three pipelines, a caller's cost estimate per dispatch for the submission budget, GPU timestamps (GPU busy ms per run), `PS2X_GS_HW_PIPECACHE` and no pipelines in a dry run (diagnostic) |
| `ps2xRuntime/CMakeLists.txt` | the three new shaders |
| `tools/er276_gs_fuzz.cpp` | `--runs N` (held targets, shared texture slots, uploads into them) |

## The draw path (`submitTile`, in GS order)

1. The record (GskState and three vertices, the calling thread's MXCSR) is ER-278's `Er278Record`. The host runs the
   shared kernel's own set-up for the box; a dropped or empty primitive reads and writes nothing and is skipped.
2. **ER-278's per-primitive path** (`recordDraw`, unchanged) draws, after closing the open pass, anything a pass cannot
   take: lines and points, a frame format outside CT32 / CT24 / CT16 / CT16S, a Z format outside ER-143's set with
   ZTE, a box outside 0..2047, frame or Z rectangles that are not pixel-disjoint, frame pages meeting Z pages,
   feedback (a texture page among its own frame / Z pages).
3. **Into the open pass** otherwise, unless a pass break applies first (the pass closes and a new one opens with
   this primitive): target (ER-276's count-mode key: FBP, FBW, frame psm; ZBP and Z psm when Z is read or written),
   RAW (a page it may read written earlier in the pass), WAR (a page it may write read earlier), alias (its frame
   pages against the pass's Z pages or back, or the pass's frame / Z page span over 4 MiB), budget (16,384 primitives,
   the pass buffer, 128 boxes on one 8 x 8 block, 16 M stale-lead pixels, 512 CLUT loads). Admitted: its record, the
   set-up, the CLUT version and the box go into the pass, its box into every 32 x 32 tile it meets.
4. **The page cache record.** A textured primitive admitted while the record may be stale and may be on a page it
   reads makes the pass a stale-lead pass (design 4.5): before the raster the GPU checks the record and, if it is
   stale, finds the first read of the pass that leaves the record's page; the raster serves the reads before it
   from the record's copy. After the raster the record becomes the page of the pass's last read with a copy of local
   memory (or stays, if nothing read or every read stayed on a stale record's page).
5. **Commands while a pass is open** are recorded at once (they run before the pass's raster): uploads, copies and
   clears only if they touch no page the pass reads or writes; CLUT loads only if they read no page it writes, the
   pass has no stale-lead candidate and the record is fresh or cannot be on a page they read; TEXFLUSH only if no
   textured primitive of the pass came before it (TEXFLUSH keeps the record's bytes). Otherwise the pass closes first.
   Readbacks, latches, snapshots, state saves / loads, resets and ReadVram / WriteVram close it.
6. **Closing** a pass stages its blob (records, tile headers and lists, the stale-lead candidates, the texture page
   set) into the pass buffer and records: the stale-lead check and finder (stale-lead passes only), the tile raster in
   dispatches of up to 120 ms of estimated work, the record update.

Sprite texture page sets: the coordinates a sprite samples, from its first and last column and row through the
kernel's own steps (each non-decreasing in its operand), mapped by the wrap mode; any NaN, infinity, conversion out
of int32 range or REGION_REPEAT keeps ER-278's whole rectangle. Triangles keep the rectangle. The next page of a page
cell is counted only for block bases that are not page aligned (checked against the page tables at start).

## Switches

- `PS2X_GS_HW_DRAW` (Unofficial; only with `PS2X_GS_RENDERER=hardware`): unset or `gpu` = the passes above; `prim` =
  ER-278's one primitive per dispatch; `ordered` = every draw by the ordered path on the GPU; `cpu` = patch 27's draws.
- `PS2X_GS_HW_BLOCKCAP=<n>` (diagnostic): fewer primitive boxes per 8 x 8 block (more passes, shorter dispatches).
- `PS2X_GS_HW_PIPECACHE=<file>` (diagnostic): the driver's compiled pipelines kept in a VkPipelineCache file (first
  compile here 347 s, then 0.02 s). Results cannot change. ER-295 owns the shipped answer.
- `PS2X_GS_HW_PASSLOG=1` (diagnostic): pass opens, admissions, closes and the commands inside them, to stderr.
- `PS2X_GS_HW_TIMING=1` (ER-278's): each dispatch alone; now timed with GPU timestamps where the queue has them.
- `PS2X_GS_HW_DRYRUN=<file>` (ER-278's): now with each dispatch's cost estimate; no pipelines are created.
- The fuzzer: `--runs N` (held targets, shared texture slots), `--trace-from S` (diagnostic: every step from S).

## Not in this change

GS-thread batching, fences and the live proof (ER-280), the hardware-float path (ER-281), the shipped first-start
pipeline compile (ER-295); narrowing triangles' texture page sets; CLUT loads inside stale-lead passes (they close it).
