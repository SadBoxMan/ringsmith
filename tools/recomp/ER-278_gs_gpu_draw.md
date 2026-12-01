# ER-278 local change to PS2Recomp: the Hardware GS renderer's draws on the GPU (description only)

This file describes, in our own words, the twenty-eighth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-278 on Mon 30 Nov 2026: the third build card (ER-144c) of the exact compute-shader GS renderer
designed in `docs/gs_compute_design.md`. The diff is `patches/er278_gs_gpu_draw.patch` (working copy
`C:\rs\recomp\patches\er278_gs_gpu_draw.patch`; SHA-1 in `patches/README.md`); it applies after patch 27. Kind: **EX
option, off by default** (it only changes the Hardware renderer, `PS2X_GS_RENDERER=hardware`, which is itself off by
default). Software is unchanged and stays the default (on its path the only new line is a call, in ER-141's check mode,
to a backend function that does nothing for Software). Findings and proofs: `docs/recomp_spike.md` section 37.

No third-party code is added (the Vulkan host, volk, Vulkan-Headers and glslang are patch 27's).

## What it changes

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_exact_kernel.h` | the triangle and the sprite split into a set-up, a per-row and a per-pixel function (`gsk_triSetup` / `gsk_triRow` / `gsk_triPixel`, `gsk_sprSetup` / `gsk_sprRow` / `gsk_sprPixel`) with the same operations in the same order for every pixel; `gsk_drawTriangle` / `gsk_drawSprite` run them in the reference's loop order (also as `...Rows` for a range of rows). Every soft-float operation is a pure function of its operands and the MXCSR bits, so a row's factors computed once per pixel give the same bits as once per row. The CPU kernel uses the same functions |
| `shaders/gs/gs_draw_par.comp` (new) | one triangle or sprite, one pixel per invocation (`gsk_triPixel` / `gsk_sprPixel`); every frame / Z access atomic; texel reads straight from local memory; the page of the last texel read, as `((pixel index + 1) << 9) \| page` with one `atomicMax` per invocation |
| `shaders/gs/gs_draw_aux.comp` (new) | the texture page cache record around a textured primitive of that path: mode 0, the stale check (the record's page is in the primitive's texture page set and its 8 KiB copy differs from local memory); mode 1, the record set to the page of the last read with a copy of local memory |
| `shaders/gs/gs_draw.comp` | the ordered path for the backend too: one primitive, a range of pixel indices of its box (row-major, the reference's order), and a condition word (run only when mode 0 found the record stale) |
| `shaders/gs/gs_common.glsl` | `ER278_PARALLEL`: the texel hook of the parallel path; the record loaders (`er278_state`, `er278_vtx`) shared by the draw shaders |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | two more pipelines (`gs_draw_par`, `gs_draw_aux`); `vkQueueSubmit` / `vkWaitSemaphores` errors are logged (`[er278]`); a GPU work budget per submission (submits, without waiting, once the recorded work is estimated over 300 ms); `PS2X_GS_HW_TIMING` (dispatch timing) and `PS2X_GS_HW_DRYRUN` (no GPU work, commands to a file), both diagnostic |
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | `PS2X_GS_HW_DRAW`; `recordDraw` (the per-primitive decision and dispatches); the host's "record is fresh" tracking (including a loaded capture's record, compared with local memory once the frontend has copied it in); page coherence for GPU draws (the pages a draw may write become GPU-newer, the record GPU-newer after a textured draw); with `PS2X_GS_THREAD=check` the GPU pages are pulled into the host mirror only at the check's drains (`Er278SyncHostMirror`), no longer after every call; stats (the self-test's own commands no longer counted); self-test part (d) |
| `include/runtime/gs/gs_backend.h`, `src/lib/gs/gs_frontend.cpp` | `Er278SyncHostMirror` (a no-op for Software), called by ER-141's check right after its two drains (`er141ShadowSyncUnlocked`, `er141CheckStateUnlocked`), the only places the frontend reads local memory directly |
| `include/runtime/gs/gs_cpu_backend.h`, `src/lib/gs/gpu/er276_kernel_backend.inl` | `Er278Record`: the shared kernel's primitive record of a batch, built by the same code as ER-276's kernel draw (moved into `er276BuildPrim`, unchanged) |
| `ps2xRuntime/CMakeLists.txt` | the two new shaders |
| `tools/er276_gs_fuzz.cpp` | `--akernel` (side A is the CPU kernel instead of Software), `--spread` (frame, Z and textures in separate areas, so most primitives take the parallel path) |

## The draw path (`recordDraw`, one primitive per dispatch, in GS order)

1. The record (GskState and three vertices, the calling thread's MXCSR) is built by `Er278Record`, the code the CPU
   kernel draws from. The box (the triangle's clamped bounding box, the sprite's clamped rectangle) comes from the
   shared kernel's own set-up run on the host; a dropped or empty primitive reads and writes nothing and is skipped.
2. **Parallel** when all of these hold, else **ordered**:
   - a triangle or sprite (lines and points: ordered);
   - frame format CT32 / CT24 / CT16 / CT16S; with TEST.ZTE on, Z format Z32 / Z24 / Z16 / Z16S (ER-143's sets);
   - the frame rectangle and (with ZTE) the Z rectangle pairwise disjoint pixel by pixel: x below FBW x 64 and the
     page span within 4 MiB (patch 27's upload rule; the swizzle is one to one inside a page);
   - frame pages and Z pages apart;
   - no page of the conservative texture page set among the frame and Z pages (no feedback). The set is the texture
     rectangle from 0 to the largest coordinate each wrap mode can return (REPEAT / CLAMP: size - 1, REGION_CLAMP: MAX,
     REGION_REPEAT: MIN | MAX), each page and the next.
3. Parallel: every pixel reads and writes only its own frame / Z bits (atomic AND / OR, so 16-bit neighbours sharing a
   word cannot disturb each other) and reads texels no invocation writes, so the order of invocations cannot change a
   result.
4. The texture page cache record (design 4.5). A read before the primitive's first miss returns the record's copy,
   which differs from local memory only if the record is stale. If the host can prove the record fresh (or its page
   outside the primitive's texture set), the primitive runs as above; otherwise mode 0 checks it on the GPU. For a
   primitive of up to 1,024 pixels the GPU decides (the parallel dispatch returns when the record is stale and
   conditional ordered dispatches draw it instead, no wait); for a larger one the host reads the check's answer back
   at once (one wait) and records only the path that applies. After a textured parallel primitive, mode 1 sets the record to the page of its last read (in the
   reference's read order) with a copy of local memory: the reference's record after such a primitive (the copy is
   taken at the last miss, and nothing the primitive writes is read).
5. Ordered: `gs_draw.comp`, one invocation, the reference's loops literally (eager page cache), in ranges of 256
   pixel indices of the box per dispatch (the reference's order across dispatches); lines and points in one dispatch.
   The budget comes from the Windows GPU timeout: one GPU thread takes about 0.2 ms per pixel in soft float, and
   Windows resets the GPU when a dispatch runs for about 2 s (32,768 pixels per dispatch did, twice, and 2,048 once
   with four fuzz jobs sharing the GPU; at 256 the worst measured dispatch is 77 ms; spike 37.7).
6. Submissions: Windows also times a whole submission, even when every dispatch in it is short (one menu capture put
   1,120 ordered dispatches, about 57 s of work, into one submission and reset the GPU twice). The Vulkan host
   estimates the work it records (an ordered draw 0.25 ms per pixel of its range, a whole primitive 50 ms, any other
   dispatch 5 ms) and submits without waiting once the estimate passes 300 ms. Order and barriers are unchanged, so
   results are too.

The texture set is conservative: a sprite that samples only part of a large texture still counts every page of it, so
a sprite drawn into the same pages (the movie captures' full-screen frames) takes the ordered path although ER-276's
exact census found no real feedback there. Exact, but one GPU thread per such sprite (ER-279's page tracker can
narrow the set to the coordinates the primitive samples).

"Fresh" (host side): the record's copy equals local memory for its page, or it holds no page. TEXFLUSH and Reset make
it fresh (no page); every write (draws, uploads, copies, clears, WriteVram) to a page the record can be on makes it
possibly stale; an ordered primitive with feedback makes it possibly stale; LoadCaptureState makes it unknown. The
pages it can be on grow with every textured primitive and CLUT load until the next TEXFLUSH.

## Switches

- `PS2X_GS_HW_DRAW` (Unofficial name; only with `PS2X_GS_RENDERER=hardware`): unset or `gpu` = the path above;
  `ordered` = every draw by the ordered path on the GPU; `cpu` = patch 27's draws (the shared kernel on the CPU on the
  host mirror), kept as the fallback.
- `PS2X_GS_HW_TIMING=1` (diagnostic): every dispatch alone in a submission, timed on the host; dispatches over
  `PS2X_GS_HW_TIMING_MS` (default 50) printed with their push constants, a per-pipeline summary at exit. Slow (every
  dispatch waits); results unchanged.
- `PS2X_GS_HW_DRYRUN=<file>` (diagnostic): nothing is sent to the GPU; every dispatch, copy, fill and submit is written
  to the file and the start-up self-test is skipped. The host-side decisions still run (results are garbage); used to
  find the over-long submission without risking another driver reset.
- Everything else as in patch 27.

## Not in this change

Passes, binning, the page tracker and pass-level page cache records (ER-279), batching and the live proof (ER-280), the
hardware-float path (ER-281), the first-start pipeline compile (ER-295).
