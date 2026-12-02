# ER-281 local change to PS2Recomp: the hardware-float path of the Hardware GS renderer (description only)

This file describes, in our own words, the thirtieth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-281 on Tue 1 and Wed 2 Dec 2026: the sixth build card (ER-144f) of the exact compute-shader GS renderer
designed in `docs/gs_compute_design.md` (section 4.2, "HF"). The diff is `patches/er281_gs_hardfloat.patch` (working
copy `C:\rs\recomp\patches\er281_gs_hardfloat.patch`; SHA-1 in `patches/README.md`); it applies after patch 29. Kind:
**EX option, off by default** (`PS2X_GS_HW_ARITH=hf`, only inside the Hardware renderer, `PS2X_GS_RENDERER=hardware`,
which is itself off by default). Software is unchanged and stays the default; the Hardware renderer's soft-float
raster (ER-279) stays its default and the reference. Findings and proofs: `docs/recomp_spike.md` section 39.

No third-party code is added (the Vulkan host, volk, Vulkan-Headers and glslang are patch 27's).

## What it changes

| File | What |
|---|---|
| `shaders/gs/gs_hardfloat.glsl` (new) | the shared kernel's per-pixel float and double operations on the GPU's fp32 / fp64 units (add, sub, mul, div, compares, the conversions, floorf, float to double, the binary64 add / mul and (u32)double), each `precise` (no fused multiply-add), mapped onto the kernel's soft-float names by `#define`, so `gs_exact_kernel.h` compiles unchanged into HF code; the range rule (every result noted, the pixel's verdict `hf_bad()`) and the exact division (integer correction of the GPU's quotient) |
| `shaders/gs/gs_tile_hf.glsl`, `gs_tile_hf_rte.comp`, `gs_tile_hf_rtz.comp` (new) | ER-279's tile raster in hardware float, one pipeline per rounding mode (SPIR-V float controls RoundingModeRTE / RoundingModeRTZ and SignedZeroInfNanPreserve); a pixel that meets a primitive the host did not clear, or a result out of range, writes nothing for it and goes on the deferred list from that primitive on |
| `shaders/gs/gs_tile_defer.comp` (new) | the deferred pixels in soft float (ER-279's per-pixel functions), one invocation per pixel, dispatched indirectly right after each HF tile dispatch |
| `shaders/gs/gs_hftest.glsl`, `gs_hftest_rte.comp`, `gs_hftest_rtz.comp` (new) | the per-operation proof: HF against SF on the GPU for generated operands |
| `tools/er281_hf_optest.cpp` (new) | runs that proof (both modes, every generator, calibrated dispatches; `--swap-mx` is the negative control); also counts, as evidence, the marked cases whose HF bits really differ and the divisions whose GPU quotient was not SSE's |
| `shaders/gs/gs_common.glsl` | includes `gs_hardfloat.glsl` when `ER281_HF` is defined (nothing changes for the other shaders: their SPIR-V is byte-identical) |
| `src/lib/gs/gpu/gs_exact_kernel.h` | `GSK_HF_GUARD`: `gsk_pixel` writes nothing when `hf_bad()` (defined only by the HF shaders) |
| `src/lib/gs/gpu/gs_gpu_backend.cpp` | `PS2X_GS_HW_ARITH`; a start-up self-test of every HF operation against SF on this device, both modes (`hfSelfTest`, 44 M cases, a few milliseconds; any mismatch keeps the raster on SF); per tile primitive the HF class (record word 121); a pass break when the rounding mode changes (HF on only); the HF and deferred dispatches in `flushPass`; counters (`[er281] hardware float:` line) |
| `src/lib/gs/gpu/er277_vk.h`, `er277_vk.cpp` | five pipelines; the float controls checked at start (HF pipelines only where the device has them, `shaderFloat64` enabled); the 32-bit float-control execution modes added to the HF modules (glslang keeps one width per mode); an indirect dispatch; the scratch buffer usable as indirect arguments; `PS2X_GS_HW_PIPESTATS` / `PS2X_GS_HW_PIPESTATS_ONLY` (diagnostic: the driver's register, binary and spill statistics) |
| `ps2xRuntime/CMakeLists.txt` | the five shaders and their includes; the `er281_hf_optest` target |

## Why each HF operation gives the SSE bits (gs_hardfloat.glsl)

The kernel's reference is MSVC's x86 SSE scalar code under the primitive's MXCSR (ER-276's inventory). HF draws a
primitive only if its MXCSR is round-to-nearest or round-toward-zero with FTZ = DAZ = 0, in the pipeline of that mode.
Vulkan makes add, sub and mul correctly rounded in the declared mode; it does not promise denormals on this GPU
(`shaderDenormPreserveFloat32 = false`) nor a correctly rounded division. So:

- **The range rule.** Every binary32 value of an HF pixel must be zero or have magnitude 2^-100 to 2^101 (binary64:
  zero or 2^-900 to 2^901). The host checks every float input of the primitive's pixel path (triangle set-up values,
  STQ vertex s / t / q, vertex z, sprite set-up values); in the shader every result is noted. For operands in range a
  non-zero exact sum is a multiple of 2^-123 and below 2^102 (normal), a product is either normal (correctly rounded on
  both) or out of range (noted, including a zero from two non-zero operands), so with no noted result every add, sub
  and mul equals SSE. A pixel with any result out of range is drawn again by soft float.
- **Division.** The GPU's quotient is a candidate. It is corrected by exact integer comparisons of candidate x divisor
  (24 x 24-bit products, 64-bit) with the dividend: toward zero, the largest q with q x B <= A; to nearest, A / B
  between the midpoints below and above q, ties to the even q. A candidate far out (exponent off), more than 4
  correction steps, or a zero divisor sends the pixel to soft float.
- **Conversions.** `(int)float` is written out (truncation below 2^31, INT_MIN otherwise, any input); `(float)int`
  is exact for |i| <= 2^24 and INT_MIN (others go to soft float); float to double is exact for values in range; floorf
  is exact; `(u32)double` is the low half of the int64 truncation, INT64_MIN beyond 2^63 (any input).
- **Compares** are exact for values in range.

## The raster with HF (flushPass)

A pass whose primitives the host cleared (word 121 = the pass's mode) draws its tiles with `gs_tile_hf_<mode>`; each
pixel runs its tile's primitives in GS order as in ER-279. The first primitive a pixel cannot draw in HF (not cleared,
or `hf_bad()`) puts the pixel and that list position on the deferred list; `gs_tile_defer` (soft float) draws the
pixel from there on, in the same pass, right after. Exact because inside a pass no pixel affects another (ER-279's page
tracker): a pixel's primitives only need to run in GS order on that pixel, and the last-read keys (atomicMax) and the
stale-lead counters (sums) do not depend on which dispatch adds them. Both dispatches keep ER-279's soft-float time
estimate for the submission budget (neither can take longer). A pass with no cleared primitive uses ER-279's
`gs_tile`. With HF on, a pass also breaks where the rounding mode changes ("rounding-mode breaks", 0-4 per capture).

## The start-up self-test

With `PS2X_GS_HW_ARITH=hf` the backend first runs the per-operation proof's shaders on 1,048,576 cases of each
operation and operand generator in both rounding modes (44,040,192 cases). Any case HF did not mark whose bits differ
from SF keeps the raster on soft float (logged). This is what protects other GPUs and drivers: on this one the GPU's
division is correctly rounded and its fp32 results outside the range rule still match SSE (er281_hf_optest's evidence
counters), so the range rule and the division correction never change a result here; they are kept because Vulkan
does not promise either. ER-279's self-test part (e) then runs the pass path with HF.

## Switches

- `PS2X_GS_HW_ARITH` (Unofficial; only with `PS2X_GS_RENDERER=hardware`): unset or `sf` = ER-279's soft-float raster
  (the reference); `hf` = the hardware-float raster where proven, soft float for the rest. Without the float controls
  on the device, `hf` logs it and stays on soft float.
- `PS2X_GS_HW_PIPESTATS=1` (diagnostic): the driver's statistics of each pipeline; `=2` or
  `PS2X_GS_HW_PIPESTATS_ONLY=<names>` creates (only those) pipelines, prints and stops the Hardware host (Software then
  replays; no GPU work).
- The proof tool: `er281_hf_optest [--quick] [--scale F] [--seed N] [--mode rte|rtz|both] [--ops ...] [--swap-mx]`.

## Not in this change

CLUT loads (still ER-277's one-invocation path), uploads and copies on the ordered path, GS-thread batching and the
live proof (ER-280), the shipped first-start pipeline compile (ER-295).
