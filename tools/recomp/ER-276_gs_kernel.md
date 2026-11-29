# ER-276 local change to PS2Recomp: the exact GS kernel on the CPU (description only)

This file describes, in our own words, the twenty-sixth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-276 on Sat 28 - Sun 29 Nov 2026: the first build card (ER-144a) of the exact compute-shader
GS renderer designed in `docs/gs_compute_design.md`. The diff is `patches/er276_gs_kernel.patch` (working copy
`C:\rs\recomp\patches\er276_gs_kernel.patch`; SHA-1 in `patches/README.md`). Kind: **diagnostic, off by default**.
With `PS2X_GS_KERNEL` unset the game and every tool run exactly the code they ran before (one test of a member
variable per GS call). Findings and proofs: `docs/recomp_spike.md` section 35.

## What it adds

| File | What |
|---|---|
| `src/lib/gs/gpu/gs_softfloat.h` (new) | Soft float: x86 SSE scalar arithmetic with integer operations only, in a C++ / GLSL common subset. binary32 add / sub / mul / div, binary64 add / sub / mul, comiss / ucomisd compares, minss / maxss, cvttss2si, cvtsi2ss, cvtss2sd, cvttsd2si (64-bit destination), floorf / ceilf (roundss), fabs. Every function takes the MXCSR control bits: rounding control, FTZ, DAZ. SSE's NaN rules, default NaN and integer indefinite. Nothing copied from another library |
| `src/lib/gs/gpu/gs_exact_kernel.h` (new) | The shared kernel: Software's draw paths written once in the common subset with every float / double operation through `gs_softfloat.h`, in the order MSVC compiles them (ER-276's disassembly inventory, `tools/recomp/ER-276_float_inventory.md`). Covers triangles, triangle strips and fans, sprites, lines, points, every frame / Z / texture psm (the original paths' generic ones included), CLUT lookup and CLUT loads (with the CLD decision), point and bilinear sampling, every wrap mode, texture functions, fog, alpha / destination-alpha / depth tests, blending, FBA, FBMSK, 16-bit packing, local-memory addressing and the RMW rules. Memory, page tables, the texture page cache and the CLUT come through hooks the includer provides, so the same text can sit in a C++ struct or a GLSL shader |
| `src/lib/gs/gpu/er276_kernel_backend.inl` (new) | The diagnostic backend: `GSCpuBackend` draws every primitive and runs every CLUT load through the kernel on its own local memory, CLUT and texture page cache (used eagerly, after settling ER-143's deferred copy), so captures, ER-141's check mode and the replay compare it with Software directly. The Count mode adds the instrumented counters of design 4.5 / 5.1: real stale page-cache reads (cache bytes differ from local memory), with the read indices against the primitive's first miss; the exact pages each primitive reads and writes; pass breaks by reason under the soft-float and hardware-float rules; ordered-path triggers (feedback, frame / Z alias, x >= FBW x 64, the 4 MiB wrap, primitive type / format) |
| `include/runtime/gs/gs_cpu_backend.h`, `src/lib/gs/gs_cpu_backend.cpp` | `Er276Mode` and its switch; one test per call in `DrawPrimitive` and `LoadClut` (kernel path when on), and in Count mode one event call in `BeginTransfer`, `TextureFlush`, `ClearFramebuffer`, `ReadVram`, `SnapshotVram`, `ConsumeLocalToHostBytes` and `ResetUnlocked`; the `.inl` included at the end |
| `src/lib/gs/er145_gs_present.inl` | Count mode: a presenter latch is counted as a readback |
| `src/lib/gs/gs_frontend.cpp` | ER-141's check-mode shadow backend is set to Software explicitly (so `PS2X_GS_KERNEL=1 PS2X_GS_THREAD=check` compares the kernel with Software at every presented frame and readback); one start-up line `[er276] draws: ...` when the switch is on |
| `tools/er142_gs_replay.cpp` | Count mode: prints each replay's `[er276]` counters |
| `tools/er276_gs_fuzz.cpp` (new), `CMakeLists.txt` | The random-primitive fuzzer `er276_gs_fuzz` (CMake target, not built by default; `tools/recomp/build_er276_fuzz.bat`): Software and the kernel on two copies of the same random local memory, the same random primitives, CLUT loads and TEXFLUSHes, each primitive under a random MXCSR; local memory and the backend state compared after every call |

## Switch

`PS2X_GS_KERNEL`: unset or `0` = off (Software); `1` = primitives and CLUT loads through the kernel; `count` = the
same plus the counters (`er142_gs_replay` prints them per replay). Read once at start. The ER-141 check-mode shadow is
always Software. Transfers, clears, readbacks and the presenter stay Software's code (they are ER-144b's).

## Tests outside the runtime

`tools/recomp/er276_softfloat_tests.cpp` (`build_er276_tests.bat`, output in `C:\rs\recomp\work_er276\bin`): every
soft-float operation against the host CPU's own SSE instruction (and the CRT's floorf / ceilf), in all 16 MXCSR
modes; `exhaustive` runs every binary32 bit pattern (and every int32) for the unary operations.

## Not in this change

No GPU code, no Vulkan, no shader build: the GLSL side of the common subset is written to the subset's rules but was
not compiled (no glslang here; ER-144b brings it through FetchContent). Software's code paths are untouched.
