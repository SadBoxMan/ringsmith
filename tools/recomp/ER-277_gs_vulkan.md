# ER-277 local change to PS2Recomp: the Hardware GS renderer's Vulkan host and non-draw commands (description only)

This file describes, in our own words, the twenty-seventh local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-277 on Sun 29 Nov 2026: the second build card (ER-144b) of the exact compute-shader GS
renderer designed in `docs/gs_compute_design.md`. The diff is `patches/er277_gs_vulkan.patch` (working copy
`C:\rs\recomp\patches\er277_gs_vulkan.patch`; SHA-1 in `patches/README.md`). Kind: **EX option, off by default**.
With `PS2X_GS_RENDERER` unset (or `software`) the game and every tool run the Software renderer exactly as before;
the only change on that path is that the presenter's page snapshot is now reached through the backend interface
(the same functions). Findings and proofs: `docs/recomp_spike.md` section 36.

## Third-party code (FetchContent only, nothing vendored)

| What | Pinned to | Licence | Use |
|---|---|---|---|
| KhronosGroup Vulkan-Headers | `vulkan-sdk-1.4.341.0` (commit `b5c8f996`) | Apache-2.0 OR MIT | headers, compiled into the runtime |
| zeux volk | `vulkan-sdk-1.4.341.0` (commit `d979819f`) | MIT | loads `vulkan-1.dll` at run time (no import library, no SDK) |
| KhronosGroup glslang | `vulkan-sdk-1.4.341.0` (commit `f0bd0257`) | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0; its Bison parser `glslang_tab.cpp` GPL-3.0-or-later with the Bison exception | build-time shader compiler only (`glslang-standalone`); nothing of it is linked into the game |

All are compatible with the project's GPL-3.0. The tag matches this machine's Vulkan driver version (1.4.341).
`tools/recomp/build_er277.bat` takes the sources from `C:\rs\recomp\work_er277\deps` (shallow clones of exactly these
commits) when present, else FetchContent clones them. The SPIR-V is generated into the build tree
(`out/game/ps2xRuntime/er277_shaders/er277_spv_*.h`) and is never committed.

## What it adds

| File | What |
|---|---|
| `ps2xRuntime/CMakeLists.txt` | option `PS2X_GS_HARDWARE` (ON; off on Vita / Android): the three FetchContent dependencies, `ps2x_volk`, one custom command per shader (glslang `-V --target-env vulkan1.3`, embedded as a `uint32_t` array), the two new sources, the define `PS2X_GS_HARDWARE=1` |
| `shaders/gs/gs_common.glsl` (new) | what every shader shares: the descriptor set (local memory 4 MiB, the eight page tables, staging, page cache record, CLUT versions, scratch, readback), the shared kernel's memory hooks in GLSL (`gsk_pageTable`, `gsk_load` / `gsk_store`, `gsk_texLoad` through the eager page cache record, `gsk_clut`), and a pixel write that changes exactly the bits the reference changes (atomic AND / OR) |
| `shaders/gs/gs_upload.comp`, `gs_copy.comp`, `gs_readback.comp`, `gs_clear.comp`, `gs_clut.comp` (new) | the non-draw commands: host-to-local uploads (ER-253's write rules), local-to-local (two-phase or ordered), local-to-host packing, clears, one CLUT load into a new CLUT version through the shared kernel's `gsk_clutLoad` |
| `shaders/gs/gs_sftest.comp`, `gs_draw.comp` (new) | the start-up self-test: soft float on the GPU, and the shared kernel's draw (ordered, one invocation) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` (new) | the Vulkan host: volk, a Vulkan 1.3 instance and device created headless by the backend (no window, no swapchain), device choice (`PS2X_GS_HW_DEVICE=<index>`, else the first discrete GPU with Vulkan 1.3, `shaderInt64` and a compute queue), a compute queue (a compute-only family first), the buffers, one pipeline per shader, command buffers with a full barrier between commands, a timeline semaphore, the staging ring; logs the loader, every device, the chosen adapter and driver, the active layers (design Q10) and each module's size and SHA-256 |
| `src/lib/gs/gpu/gs_gpu_backend.cpp`, `include/runtime/gs/gs_gpu_backend.h` (new) | `GSGpuBackend` (Unofficial name): every `GSRasterBackend` call; the non-draw commands on the GPU; draws through the ordered path, which in this card is the shared kernel on the CPU (a `GSCpuBackend` in ER-276's kernel mode on the frontend's local-memory buffer); the page coherence between the GPU buffer and that host mirror (8 KiB pages, both / host newer / GPU newer); CLUT versions (1,024 slots) and the page cache record moving between GPU and the draw engine; `SaveCaptureState` / `LoadCaptureState` in GSCpuBackend's "CPU1" layout; the presenter page snapshot from the GPU buffer; the start-up self-test; `PS2X_GS_RENDERER` |
| `include/runtime/gs/gs_backend.h` | three virtual functions for the presenter's page snapshot (`PresentPagesSupported`, `SnapshotPresentPages`, `PresentFromPageSnapshot`) and the mask type |
| `include/runtime/gs/gs_cpu_backend.h` | GSCpuBackend implements those three by calling its ER-145 functions; `Er277SetDirtyPages` (the draw engine's written pages) |
| `src/lib/gs/gpu/er276_kernel_backend.inl` | the kernel's `gsk_store` marks the page it writes when a dirty-page set is attached (nullptr by default) |
| `src/lib/gs/gpu/gs_softfloat.h`, `gs_exact_kernel.h` | `GSK_U64(x)` no longer pastes a suffix (`x##ull` / `x##ul`): glslang's preprocessor rejects that paste. Every use now writes the `ul` suffix itself (the same 64-bit values in C++ and GLSL) |
| `src/lib/gs/gs_frontend.cpp` | the backend choice (`PS2X_GS_RENDERER=hardware`, once per process, with a log line and Software when it cannot start); the two ER-145 sites (the latch's `dynamic_cast<GSCpuBackend *>` and the `kEr145SnapshotPages` ring command) call the backend interface |
| `tools/er276_gs_fuzz.cpp` | `--hw` (B is the Hardware backend, its memory read through `SnapshotVram`), `--xfer` (random uploads, local-to-local, local-to-host with the bytes compared, clears with their answers compared, single-pixel writes; the transfer state compared), `--every N` |

## Switches

- `PS2X_GS_RENDERER`: unset or `software` = Software (unchanged, the default); `hardware` = this backend. If Vulkan
  1.3, a suitable device or the self-test fails, the log says why and Software runs.
- `PS2X_GS_HW_DEVICE=<index>`: the Vulkan device to use (the log lists them).
- `PS2X_GS_THREAD=check` with `hardware`: ER-141's check mode compares Hardware with a synchronous Software shadow;
  the backend then keeps the host copy of local memory whole after every call (the check reads it).
- The draw engine follows the existing switches (`PS2X_GS_RASTER`, `PS2X_SPRITE_FLIP`, `PS2X_GS_EXACT_CONSTANT`).

## Not in this change

Draws on the GPU (ER-278: the shared kernel already compiles and runs on the GPU, but only the self-test uses it),
passes, binning and the page tracker (ER-279), batching and live proof (ER-280), the hardware-float path (ER-281).
