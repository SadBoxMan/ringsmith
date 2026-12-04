# Exact compute-shader GS renderer (the Hardware rendering mode): design (ER-144)

Written by ER-144 (Opus 5.5, xhigh), Sat 28 Nov 2026, from 14:42 Eastern. **Design only: nothing is built, no runtime
file changed, no game or PCSX2 run.** The build cards that follow are in section 10. Code citations are to
`C:\rs\recomp\game_build\ps2xRuntime` as read on Sat 28 Nov 2026: PS2Recomp plus the local patches, including
ER-270's patch 24, which was in the tree while this card read it and was committed during the card (Recomp
`275483f`, section 1.4). The numbers
about what the game draws come from a read-only census of the 13 readable GS captures on
`E:\Claude\Project Ringsmith\captures\gs` (scripts and outputs in `C:\rs\recomp\work_er144`, outside git, section 12).
The GPU facts come from `vulkaninfo` on this machine. Labels this document invents (SF / HF path, pass, page tracker,
cache record, stale lead, shared kernel, dual residency, the switch names and the build-card letters) are
**Unofficial**. Every speed figure is **Unconfirmed** until a build card measures it.

## 0. Short answer

- **What "exact" means.** Hardware mode must give, for every input stream, the same bytes as the Software renderer
  (`GSCpuBackend`, `gs/gs_cpu_backend.cpp` with ER-143's `er143_gs_raster.inl`). That covers local memory, every
  local-to-host byte, every `ClearFramebuffer` answer, every presented frame and the backend state ER-142 captures
  (CLUT, CBPs, **the texture page cache**, transfer state, local-to-host buffer). The reference is that C++ code, not
  the GS hardware. Its float and double arithmetic depends on the host MXCSR (PATH1 runs in round-toward-zero, PATH3
  in round-to-nearest; ER-141). So "exact" means reproducing x86 SSE scalar arithmetic operation by operation, in
  the code's order, with the same rounding mode.
- **API: Vulkan 1.3 compute, headless, on ER-141's GS thread.** This machine has an NVIDIA GeForce RTX 3050 (Vulkan
  1.4.341, driver 610.47). It offers round-toward-zero and round-to-nearest execution modes for fp32 and fp64, int64,
  64-bit atomics and timeline semaphores. It does **not** guarantee fp32 or fp64 denormal behaviour
  (`shaderDenormPreserveFloat32 = false`, `shaderDenormFlushToZeroFloat32 = false`), and Vulkan division is not
  correctly rounded. Frames go back to the existing raylib / OpenGL presenter through a readback at first. No
  swapchain, no OpenGL interop, no presenter change.
- **Arithmetic: two paths from one kernel source.** **SF** (soft float) does every float and double operation of
  the reference with integer instructions. Integers are exact by SPIR-V's definition, so SF is exact by
  construction, on any Vulkan GPU, whatever the driver does with floats. **HF** (hardware float) uses native fp32 /
  fp64 under the matching rounding-mode pipeline, `NoContraction` on every operation, exact division by an fp64
  residual check, explicit conversions, and a host-side range guard that sends any primitive that could meet a
  subnormal or non-finite value to SF. SF is the proof reference and the fallback. HF is the speed path, proven
  equal to SF. The kernel is written once in a C++ / GLSL common subset (a **shared kernel** header), so the same
  source runs on the CPU against Software before any GPU exists.
- **What the game uses** (census of 13 captures, section 3.2): frame **CT32 only**; Z **Z24 and Z32**; textures
  **T8 / T4 with CT32 CSM1 CLUTs, and CT32**; uploads T8 / CT32; **tristrips and sprites only** (no lines, points,
  triangles or fans); STQ bilinear for 3D, UV bilinear for movies, STQ nearest for logos and menus; TFX
  modulate / decal; five blend equations; alpha test LESS and NEVER with KEEP / FB_ONLY; ZTE with GREATER / ALWAYS;
  fog on almost every 3D primitive; MXCSR round-to-nearest or round-toward-zero, FTZ = DAZ = 0 always. Not used:
  DATE, FBMSK, FBA, PABE at draw time, CT16 / CT24 frames, Z16, frame reinterpretation. The game sets mipmap,
  AA1 and COLCLAMP fields that Software ignores, so Hardware ignores them too.
- **Ordering: tile-binned passes with a page tracker.** One pass is a run of primitives with one frame / Z target.
  Each tile workgroup loops over its primitives in GS order, one thread per pixel, so overlapping primitives land
  in order. Passes break where a page dependency (render-to-texture, a transfer, a readback, a latch) or a
  rounding-mode change requires it. The census finds **4 to 20 passes per gameplay frame** and **no** feedback,
  frame / Z aliasing or render-to-texture dependency in any capture. Menus and logos break more often (124 and 357
  passes) because they reuse a texture area between uploads.
- **The texture page cache is exactly modelled.** It is real output state (ER-142). It can make a read stale only
  for the reads before the first miss after the cached page was written. A conservative page-level model finds no
  risk in 12 captures. In the FromSoftware logo, an exact float32 probe shows that each sprite's first read misses,
  so no stale read happens there either (section 4.5). The design still carries the exact mechanism, a cache record
  per pass plus a "stale lead" prefix, and build card ER-144a counts real stale reads with an instrumented replay.
- **Proof.** Soft-float unit tests against the CPU's own SSE results; the shared kernel on the CPU against Software
  over every capture; the GPU kernel against the same kernel on the CPU; a randomised primitive fuzzer; the full
  `er142_gs_replay` matrix; ER-141's check mode with Software as the shadow (VRAM, backend state, readbacks,
  presented frames). Done means 0 differences over the named captures and live scenes (section 6.3).
- **Speed (Unconfirmed).** On the GS thread, the 20-52 ms of CPU rasterising (ER-272) becomes about 2-5 ms of
  encoding and page tracking. The GPU does about 1-3 ms per gameplay frame on the HF path, or 5-15 ms on the SF
  path. **Recommendation: build ER-144, not ER-252.** ER-252's best case (2-3x) leaves the NEWGAME cutscene's
  heavier part at 17-25 ms, still GS-bound. ER-144 covers every scene, and its page tracker is the piece ER-252
  would need anyway. ER-252 stays parked unless LuciDin wants the Software default itself at 60 FPS (open
  question Q1).
- **Build: six Opus-high cards** (ER-144a to f, section 10), one recomp card at a time. The first needs no GPU code
  (the shared kernel and soft float on the CPU, proven against Software, plus a capture run of the missing scenes).

## 1. The reference and the interface

### 1.1 What Hardware must reproduce

The backend interface is `GSRasterBackend` (`include/runtime/gs/gs_backend.h`). The frontend (`GS`,
`gs/gs_frontend.cpp`) parses GIF packets, assembles vertices and builds one `GSPrimitiveBatch` per primitive
(`GS::buildDrawBatch`, gs_frontend.cpp:1994). Each batch holds the vertices with float x / y / q / s / t, a double
z, u / v, colour and fog, and the whole draw state. The frontend calls `Submit` per primitive (`GS::vertexKick`,
:1778), `LoadClut` on every TEX0 / TEX2 write (:1493, :1524; the backend applies CLD), `BeginTransfer` on TRXDIR
(:1634), `UploadImage` for IMAGE data and HWREG, `TextureFlush` on TEXFLUSH (:1665), `ClearFramebuffer` from the
HLE libgraph clears, `ConsumeLocalToHostBytes` from HLE StoreImage, and `Present` / `PresentFromSnapshot` from
the presenter. Since ER-141 these calls run in order on the GS thread through a ring (`gs/er141_gs_thread.cpp`).
Each one carries the caller's MXCSR control bits.

Hardware is a new `GSRasterBackend` (`GSGpuBackend`, Unofficial name). The frontend, the HLE stubs, the ER-141
ring and the ER-142 capture hook stay as they are, so both modes receive exactly the same calls in the same order.

### 1.2 What is guest- or presenter-visible

| Output | Software code | Hardware must give |
|---|---|---|
| Local memory (4 MiB) | `m_vram` written by `WriteVramUnlocked` / `er143WritePixel` / `er253Store` | the same bytes at every readback and snapshot point |
| Local-to-host bytes | `PerformLocalToHostTransfer` (at TRXDIR = 1), `ConsumeLocalToHostBytes` | the same bytes and counts |
| Clear answer | `ClearFramebufferWrites` (static, ER-141's prediction) | the same (it depends on the context only) |
| Presented frames | `PresentFromSnapshot` / ER-145 `Er145PresentFromSnapshot` | the same pixels, size, display / source FBP, preferred flag |
| Backend state "CPU1" | `SaveCaptureState` (gs_cpu_backend.cpp:781): CLUT, CBP0 / CBP1, the texture page cache's 8 KiB and page base, transfer command and state, local-to-host buffer and read position | the same blob, field for field, so captures made in either mode replay in the other and ER-141's check compares it |
| `GetTransferSnapshot` | `m_transferState` | the same |

### 1.3 Two Software paths, one result

Software has the original per-pixel code (`DrawTriangle`, `DrawSprite`, `WritePixel`, `SampleTexture`;
`PS2X_GS_RASTER=0`) and ER-143's faster code (`Er143DrawTriangle` / `Er143DrawSprite` / `Er143Pixel` /
`Er143Sample`). ER-143 proved the two identical (spike 25.3), and the second is the default. Hardware matches both.
The rule tables below cite the ER-143 functions, which state the per-pixel expressions most directly. Lines, points
and frame formats outside CT32 / CT24 / CT16 / CT16S use the original functions (`Er143Draw` returns false,
er143_gs_raster.inl:837).

### 1.4 The reference is still moving

While this card worked, ER-270 changed the reference: twenty-fourth local patch `er270_gs_exact_constant.patch`
(Recomp `275483f`, spike 33; default on, `PS2X_GS_EXACT_CONSTANT=0` = the original). `er270ExactConstantEnabled()`
uses a vertex value as it is when all three vertices agree (r, g, b, a, fog, z), in both triangle paths
(gs_cpu_backend.cpp:1469-1479, er143_gs_raster.inl:601-611). Hardware implements both settings. ER-219 / ER-220
may change sprites and the presenter later. **Lockstep rule (proposed):** every card that changes what Software
computes changes the shared kernel in the same card, or Hardware refuses to start for that setting. Each mode
carries a raster-semantics version constant, and a mismatch logs a line and falls back to Software. ER-141's check
mode catches a missed change on the first frame that differs.

## 2. Graphics API and host (item 1)

### 2.1 This machine (read, not guessed)

| What | Value | Source |
|---|---|---|
| GPU | NVIDIA GeForce RTX 3050 (device 0x2582), discrete; no other GPU listed (a Meta and a Parsec virtual adapter are present) | `Get-CimInstance Win32_VideoController`, `vulkaninfo --summary` |
| Vulkan | instance 1.4.341, device apiVersion 1.4.341, driver 610.47, conformance 1.4.3.3 | `vulkaninfo --summary` |
| Rounding modes | RTE fp16 / fp32 / fp64: yes; RTZ fp32 / fp64: yes (fp16 no); independence ALL | `vulkaninfo` (VK_KHR_shader_float_controls rev 4, float_controls2) |
| Denormals | fp32 and fp64: neither preserve nor flush-to-zero can be requested (fp16 preserve only) | `vulkaninfo` |
| Signed zero / Inf / NaN preserve | fp16 / 32 / 64: yes | `vulkaninfo` |
| Integer | shaderInt64, Int16, Int8: yes; 64-bit buffer and shared atomics: yes | `vulkaninfo` |
| fp64 | `shaderFloat64` yes (Ampere consumer rate, about 1/64 of fp32: Unconfirmed figure, not measured) | `vulkaninfo`; rate from NVIDIA's public specs |
| Compute limits | 48 KiB shared memory, 1,024 invocations per workgroup, subgroup 32 (size control yes), storage buffers up to 4 GiB | `vulkaninfo` |
| Sync / memory | timeline semaphores, Vulkan memory model, buffer device address, `VK_EXT_external_memory_host`, `VK_EXT_host_image_copy`, `VK_KHR_external_memory_win32` | `vulkaninfo` |
| Implicit Vulkan layers | EOS overlay, NV optimus / present, OBS hook (two), Overwolf, Rockstar Social Club, RTSS, Steam fossilize / overlay, ReShade | `vulkaninfo --summary` |
| Window and present today | raylib 5.5 (FetchContent, `ps2xRuntime/CMakeLists.txt:78-84`), `PLATFORM=Desktop`, `OPENGL_VERSION=OFF` (raylib's default, desktop OpenGL 3.3 through GLFW; the 3.3 default is raylib's documented behaviour, Unconfirmed in this build's flags); `InitWindow` (ps2_runtime.cpp:734-737), `UploadFrame` with `UpdateTexture` (:476), `DrawTexturePro` (:2454) on the main thread | build tree `out/game/CMakeCache.txt`, `ps2_runtime.cpp` |
| Build | MSVC 14.41 cl, Ninja, RelWithDebInfo `/O2 /Ob1`, `/fp:precise` (ER-145), no Vulkan SDK installed, no glslang / glslc / dxc on PATH | CMake cache, `where` |

### 2.2 Which API

| API | For | Against | Verdict |
|---|---|---|---|
| **Vulkan 1.3 compute** | Explicit queues, barriers and timeline semaphores: the GS thread submits and waits on its own. SPIR-V is compiled offline, so there is no driver GLSL front end to vary. Float-controls execution modes (RTZ / RTE, NoContraction) are needed by the HF path and present here. int64 and 64-bit atomics are needed by SF and binning. Validation layers. Both precedents (section 9) use it. Cross-platform like raylib. | Bootstrap code (instance, device, memory). Needs a loader at run time (`vulkan-1.dll` is present, from the driver) and headers / a shader compiler at build time. | **Chosen** |
| OpenGL 4.3+ compute | raylib already owns a GL context, so presenting would need no interop | GL contexts are bound to one thread: the GS thread would need a second shared context made through GLFW. No float-controls rounding modes (HF impossible) and weaker sync. The driver compiles GLSL at run time, a second compiler to trust | rejected (SF alone would work, HF would not) |
| D3D12 compute | Good tools, DXC, fine on Windows | Windows-only. HLSL has no rounding-mode control for fp32 arithmetic (Unconfirmed: none known to this card) | rejected |
| D3D11 compute | Simple | No 64-bit atomics in the base API and no rounding control | rejected |

**Host shape.** A Vulkan instance and device created by the GS backend itself, on the GS thread, with no window
and no swapchain. It uses one compute queue (a second transfer queue is optional) and runs beside raylib's OpenGL
context untouched. Presented frames reach the presenter as RGBA bytes through `PresentationFrame`, exactly as now
(section 3.9). GPU-to-GL interop (`VK_KHR_external_memory_win32` with `GL_EXT_memory_object_win32`) is a later
speed step. Whether this GL driver exposes that extension is **Unconfirmed** (not read). The implicit layers above
hook instance and device creation. Overlay layers aim at swapchains, so a compute-only device should not trigger
them, but that is **Unconfirmed**. The backend logs the active layers, and a run with
`VK_LOADER_LAYERS_DISABLE=~implicit~` (a loader feature since 1.3.234) is the fallback if one misbehaves.

### 2.3 What the API guarantees, and what the design relies on

- **Integer operations** (add, sub, mul, shifts, bit ops, compares, 32 x 32 -> 64 `umulExtended`, int64) are
  exactly defined in SPIR-V, with two's-complement wrap. Everything SF does, and all addressing, CLUT, blending,
  tests and packing, is integer. These paths are exact on any conformant driver.
- **Floating point** (Vulkan spec, "Precision and Operation of SPIR-V Instructions"): add, sub and mul are
  correctly rounded. Division is not (an error bound of a few ULP; the exact figure in the current spec should be
  re-read in ER-144f). fma is not guaranteed to be fused. Rounding follows the entry point's
  `RoundingModeRTE` / `RoundingModeRTZ` execution mode when the device supports it, as this one does for fp32 and
  fp64. Denormals are implementation-defined here, because neither `DenormPreserve` nor `DenormFlushToZero` can be
  requested for fp32 / fp64. Contraction into fma is allowed unless each result carries `NoContraction` (GLSL
  `precise`). HF therefore relies only on correctly rounded add / sub / mul under a declared rounding mode, with
  `NoContraction` and `SignedZeroInfNanPreserve`. It never relies on division, fma, denormals or NaN bit patterns
  (section 4.2).
- **Conversions**: `OpConvertFToS` truncates and is undefined out of range. Every float-to-int conversion is written
  out explicitly, with the x86 "integer indefinite" result (0x80000000, or 0x8000000000000000 for 64-bit) for NaN
  and out-of-range values (section 4.4).

### 2.4 Shader toolchain and git

- **Language**: GLSL 4.60 (with `GL_EXT_shader_explicit_arithmetic_types_int64`, `GL_EXT_spirv_intrinsics` or
  glslang's float-controls layout qualifiers for the execution modes, `precise`) compiled to SPIR-V 1.5. It is
  chosen over HLSL / DXC because glslang emits the float-controls execution modes directly and the precedents use
  it. Slang is a possible later switch. The shared kernel (section 4.2) is one header in a C++ / GLSL common
  subset: integer types and operators through a small macro prelude, no pointers, no recursion. C++ includes it
  for the CPU proofs and GLSL includes it for the shaders.
- **Compiler and headers**: pinned through CMake `FetchContent`, as raylib already is (`CMakeLists.txt:78`):
  KhronosGroup `glslang` (BSD-3 / Apache-2.0; built as a host tool, so shaders compile during the build),
  `Vulkan-Headers` (Apache-2.0) and `volk` (MIT; loads `vulkan-1.dll` at run time with no import library). No
  Vulkan SDK is needed to build. The SDK's validation layers are optional for debugging, and installing it is a
  download that needs LuciDin's yes. The build embeds the SPIR-V in the executable as generated headers, and the
  backend checks each module's hash against the built one at start.
- **Git**: the shader sources, the shared kernel and the backend are our code. They go into `game_build`
  (`ps2xRuntime/src/lib/gs/gpu/`, `ps2xRuntime/shaders/gs/`) and reach Recomp as a new local patch per build card,
  with `patches/README.md` updated (order, base, SHA-1), as the project's rules require. Generated SPIR-V is never
  committed. Nothing from the game is in any shader, table or test: the swizzle tables are generated at start by
  the runtime's own `GSMem::InitLookupTables`, and tests use synthetic data plus the captures on E:.

## 3. GS memory and formats (item 2)

### 3.1 Local memory on the GPU

- One 4 MiB device-local storage buffer holds local memory, **byte for byte in the CPU backend's layout**. The CPU
  backend's `m_vram` is a linear byte array, and every psm reaches it through `PixelStorageTraits<psm>::Address` and
  the bit offset (`ps2_gs_memory.h:398-470`): page = base / 32 + (y / page height) x (bw x 64 / page width) +
  x / page width; pixel address = page x pixels per page + table[block mod 32][y mod page height][x mod page width];
  byte = (pixel address x bits per pixel + bit offset) / 8, masked with `MEMORY_SIZE - sizeof(PackedT)`; plus the
  RMW rules for C24 / Z24 (keep the top byte) and P4 / P4HL / P4HH (keep the other nibble). The shaders use exactly
  this arithmetic. The 13 page tables (`GSMem::PageTable<P>()`, u16 entries) are uploaded once at start from the
  runtime's own tables, so they are identical by construction. About 3.6 MiB in total
  (32 blocks x page pixels x 2 bytes per psm; computed, not measured).
- Reinterpretation (writing one psm and reading another, CT24 with T8H / T4HL / T4HH in its top byte, Z buffers read
  as textures) needs nothing special. Both modes address the same bytes with the same functions. The census saw no
  page sampled as another psm than it was drawn as (section 3.2).
- Snapshots (`SnapshotVram`, ER-142 capture start, check mode, `ReadVram`) read the buffer back through a
  host-visible staging buffer after a fence (4 MiB; a page set for the presenter, section 3.9). `WriteVram` and
  `LoadCaptureState` upload.

### 3.2 What the game uses (census over the 13 readable captures)

Method: `er144_census.py` walks every op record as `GS::processGIFPacket` / `writeRegisterPacked` /
`writeRegisterUnlocked` / `vertexKick` do, from the capture's own start state (frontend blob "FE01", parsed with
the layout fingerprint's sizes), and counts per drawn primitive. Format-2 captures `er200/fix_agetec` and
`fix_fmv` cannot be read (ER-255). Texture page sets are estimates (section 12).

| Capture (scene) | Prims (tristrip / sprite) | Fully clipped | Pixels: estimate (clipped box) | Passes | RC nearest / zero |
|---|---|---|---|---|---|
| ER-142 0 (in-game menu) | 1,714 / 14 | 1,105 | 585,680 (932,938) | 6 | 16 / 1,712 |
| ER-142 1 (in-game menu) | 4,206 / 14 | 1,338 | 697,578 (1,261,823) | 9 | 18 / 4,202 |
| ER-142 2 (menu) | 8 / 230 | 0 | 500,854 (514,678) | 124 | 238 / 0 |
| ER-142 3 (in-game menu) | 3,448 / 14 | 955 | 662,949 (1,178,170) | 4 | 18 / 3,444 |
| ER-142 4 (corridor) | 10,090 / 29 | 7,286 | 648,775 (1,207,368) | 20 | 407 / 9,712 |
| ER-141 0 (corridor) | 9,661 / 14 | 7,153 | 621,784 (1,163,149) | 9 | 394 / 9,281 |
| ER-141 1 (beach) | 23,116 / 14 | 14,404 | 820,230 (1,731,376) | 8 | 333 / 22,797 |
| ER-270 0 (beach) | 14,625 / 14 | 6,845 | 909,721 (1,967,612) | 8 | 333 / 14,306 |
| ER-270 1 (beach) | 22,240 / 14 | 15,555 | 930,658 (1,882,680) | 8 | 333 / 21,921 |
| ER-270 2 (beach) | 6,859 / 14 | 4,101 | 1,078,361 (2,004,723) | 6 | 333 / 6,540 |
| ER-200 Agetec (movie, 34 latches) | 0 / 40 | 0 | 5,734,400 | 34 | 40 / 0 |
| ER-200 FMV (40 latches) | 0 / 40 | 0 | 5,734,400 | 40 | 40 / 0 |
| ER-200 FromSoftware logo (57 latches) | 0 / 400 | 40 | 17,203,200 | 357 | 400 / 0 |

Features (counts are primitives over all 13 captures unless noted):

| Feature | Used | Not seen |
|---|---|---|
| Frame | CT32 (every primitive); in gameplay 640 x 224 field targets (scissor 0-639 / 0-223, offset 1728 / 1936, read from capture 4's start state) | CT24, CT16, CT16S, Z formats as frames |
| Z | Z24 GREATER + write (most 3D), Z24 ALWAYS, Z32 GREATER (corridor), Z32 ALWAYS; ZTE = 0 (movies); ZTE 1 with ZMSK 1 (menu 2) | Z16, Z16S, GEQUAL, NEVER |
| Textures | T8 + CT32 CLUT CSM1 (almost all 3D and UI), T4 + CT32 CLUT CSM1 (a few), CT32 (beach, movies) | CT24, CT16, T8H, T4HL, T4HH, CSM2, 16-bit CLUTs |
| Coordinates / filter | STQ bilinear (3D), STQ nearest (logo, menus), UV bilinear (movies) | UV nearest |
| Wrap | REPEAT / REPEAT (all but movies), CLAMP / CLAMP (movies) | REGION_CLAMP, REGION_REPEAT |
| TFX / TCC | MODULATE + TCC 1 (3D, UI), DECAL + TCC 0 (movies) | HIGHLIGHT, HIGHLIGHT2 |
| Blend (A B C D, FIX) | (0 1 0 1) alpha blend, (0 2 0 1) additive, (2 0 0 1) subtract (menu), (1 0 2 0, 0x40) and (2 2 0 0) = Cs (beach) | PABE active at a blended draw (PABE is written 59 times in menu 2, but is 0 at every blended primitive) |
| Alpha test | ATST LESS with KEEP / FB_ONLY; ATST NEVER with FB_ONLY | other ATST, ZB_ONLY, RGB_ONLY |
| Other per-pixel | fog (FGE) on almost every 3D primitive; IIP gouraud on tristrips, flat on sprites | DATE, FBMSK, FBA |
| Set by the game but ignored by Software (so by Hardware) | TEX1 mipmapping (MXL 3 with MMIN 5, MXL 6 with MMIN 1; Software samples level 0); AA1 on 81 primitives (69 in menu 2, 12 in the corridor capture); COLCLAMP = 0 in the Agetec movie (Software always clamps) | DTHE on at a draw, SCANMSK |
| Transfers | uploads T8 and CT32 (the FromSoftware logo uploads 21 M pixels across 57 latches); one local-to-local T8 -> T8 per gameplay frame; one local-to-host T8 128 x 1 per gameplay frame | local-to-local across psm |
| CLUT loads | T8 / T4 with CT32 CSM1: 1 (logo) to 464 (menu 2) per capture, 47-178 in gameplay | CSM2 |
| MXCSR | 0x7FB2 / 0x7FB3 (round toward zero, PATH1 3D), 0x1FA0 / 0x1FA2 / 0x1FB2 / 0x1FB3 (nearest); FTZ = DAZ = 0 in every record | round up / down, FTZ, DAZ |
| Triangles dropped by the \|denom\| < 0.001 rule | 1-74 per frame | - |

Designed but not exercised (built from the code, covered by the fuzzer and check mode): lines, points, triangle
lists and fans; CT24 / CT16 / CT16S frames and the original-path formats; Z16 / Z16S; every other texture psm,
CSM2, 16-bit CLUTs, TEXA paths; region wrap modes; HIGHLIGHT / HIGHLIGHT2; DATE, FBMSK, FBA, PABE; ZB_ONLY /
RGB_ONLY; rounding up / down, FTZ, DAZ.

### 3.3 Host-to-local (uploads)

`BeginTransfer` and the transfer state (`m_transferState`: x, y, total, copied, direction) are pure arithmetic on
registers. The GPU backend keeps them on the host with ER-253's exact rules (gs_cpu_backend.cpp:1707-1830,
`UploadImage`): which pixel each byte goes to, a dropped tail shorter than one pixel, x / y left on the last pixel,
the T4 nibble order. Each `UploadImage` call copies its bytes into a staging ring. A kernel then writes pixel
indices [copied, copied + n) with `Address` and the same store, each thread doing one pixel. Order inside one
upload matters only if two of its pixels share a byte. The host checks that per upload: the destination rectangle
lies within its buffer width (x < DBW x 64 for every pixel) and within 4 MiB, without wrap. Otherwise the kernel
runs that upload as one ordered loop. Uploads are ordered with draws by the page tracker (section 5.3).
ER-323 (patch 35): an upload this rectangle check cannot prove no longer takes the ordered loop. The host walks its
pixels backwards and computes each one's slot with the same addressing the kernel writes with. A pixel whose slot a
later pixel of the call writes is skipped, and the rest run one per invocation; the result is the reference's, since a
slot keeps its last write. The menus' T8 uploads with DBW 1 (pages per row 0) were the case: the walk proves them
disjoint. `PS2X_GS_HW_UPLOAD=ordered` keeps the ordered loop (spike 45).

### 3.4 Local-to-local

`PerformLocalToLocalTransfer` (gs_cpu_backend.cpp:1977-2015) reads and writes one pixel at a time, in the order
TRXPOS.DIR gives. The census found one per gameplay frame: a T8 128 x 127 copy from (0, 0) to (0, 1) at
SBP = DBP = 12864, DIR = 3. The game scrolls a 128 x 128 texture down by one row in place. **Exactness rule.** A
parallel "read everything, then write everything" copy equals the sequential loop if and only if no source pixel
is read after an earlier pixel of the same copy wrote its bytes. The host checks this exactly: it walks the copy's
pixel order once with a bitmap of written byte addresses (16 K pixels: microseconds). If the condition holds, the
copy runs as two parallel kernels with a barrier between them. Otherwise it runs as one ordered workgroup loop. The
game's DIR = 3 shift reads each row before it is overwritten (by reading the loop order; the host check confirms it at
run time), so it takes the parallel path.

### 3.5 Local-to-host (StoreImage) and the per-frame drain

`PerformLocalToHostTransfer` packs the pixels at TRXDIR = 1 time, and `ConsumeLocalToHostBytes` hands them out
later (gs_cpu_backend.cpp:2017-2097). Hardware does the same split. At `BeginTransfer` (dir 1) a pack kernel writes
the bytes (the same bpp switch and T4 pairing) into a host-visible buffer, in stream order. The host records the
fence. `ConsumeLocalToHostBytes` waits for that fence and serves the bytes. The game's one read per frame is row 127
of the scrolling texture (`T8 128 x 1` at SBP 12864, SSA 0 / 127), just before the shift above. ER-141 saw it as
the per-frame StoreImage drain, and in ER-272's cutscene it is where the game thread waits 16 ms for the GS thread.
With Hardware the wait is "GPU work queued before it, plus a fence round trip". A later step, **dual residency**
(ER-144f), would make it nearly free: the host keeps a CPU copy of every page last written by uploads or copies only
(never drawn), and serves local-to-host reads of such pages at once. The scrolling texture is exactly such a page.

### 3.6 CLUT loads and CSM

The CLUT state (`m_clut` 512 x u16, `m_clutCbp`, CLD 0-7 rules, the CSM1 index swap, the 16- / 32-bit split into
two halves, the CSA base) is kept on the host exactly as `LoadClut` / `LoadClutUnlocked` do
(gs_cpu_backend.cpp:595-679). This covers the CLD 4 / 5 "same CBP" skip, which reads no memory. The entries are
read from local memory **through the texture page cache** (`ReadTextureVramUnlocked`, an eager `Resolve`). A
GPU kernel performs each load in stream order, in entry order, and writes a new CLUT version into a ring of
1 KiB slots (1,024 slots; paraLLEl-GS uses the same idea, section 9). Each primitive carries the index of the CLUT
version it sees. Sampling then does `LookupCLUT` (CSA, CSM, the 8-bit block clamp at 240, TEXA through
`applyTexa`) in the shader, in integer arithmetic. ER-143's decoded CLUT is a speed cache of exactly those values,
not new semantics. In `SaveCaptureState` the host reads back the current version so the CPU1 blob holds `m_clut`.
**As built (ER-313, Wed 2 Dec 2026):** one load is one workgroup of 256 invocations (`gs_clut_par.comp`): the
entries' read addresses in parallel, the first entry that leaves the record's page found with an atomicMin, the
entries before it read from the record's copy (4.5's stale lead) and the rest from local memory, the last entry's page
copied into the record by the workgroup; 0.007 ms per load against 0.17 ms on one thread (spike 40).

### 3.7 Clears

`ClearFramebuffer` (gs_cpu_backend.cpp:2115-2172): the scissor rectangle of the context's frame, CT32 / CT24 or
CT16 / CT16S, FBA 0x80 on alpha, the FBMSK merge, `encodeFramePixelPSMCT16`. It runs as a sprite-like kernel in
stream order. The answer is `ClearFramebufferWrites`, which depends on the context only, so ER-141's prediction
holds unchanged.

### 3.8 Ordering of readbacks

Every readback (local-to-host, `ReadVram`, `SnapshotVram`, the presenter's page snapshot, `SaveCaptureState`) is
a command in the GPU stream at the point where the ring delivered it. The host waits on that command's timeline
value, never on "everything". The ER-141 sync points (spike 23.1) therefore map one to one: the caller drains the
ring, then the GPU backend waits for its own timeline value.

### 3.9 The presenter

ER-145's latch converts only the pages a display circuit can read (`Er145PresentPages`), from a snapshot queued at
the latch's point of the stream. For Hardware, step 1: the same page mask is copied out of the GPU buffer at that
point (about 1.1 MiB for a 640 x 448 CT32 frame, ER-145's figure) into a host snapshot. The existing CPU conversion
(`Er145PresentFromSnapshot`) then makes the frame, so presented frames are exact by reuse. Two frontend sites
assume the CPU backend and change to an interface call: `dynamic_cast<GSCpuBackend *>` in the latch
(gs_frontend.cpp:674) and the `kEr145SnapshotPages` ring command (:2373-2379). Moving the conversion to the GPU is
a later, separately proven step.

## 4. Exact rasterisation and pixel pipeline (item 3)

### 4.1 The arithmetic model

Every float and double operation in the reference is an x86 SSE scalar operation (MSVC x64, `/fp:precise`; ER-145
found no FMA in the exe and no x87 instruction in the backend, spike 23.1 / 27.5). Its result depends only on its
operands and on the MXCSR control bits: RC (four rounding modes), FTZ and DAZ. ER-141 hands those bits to the
backend per command. For each primitive Hardware receives the MXCSR the primitive was drawn under, and evaluates
every operation of the reference in the reference's order with that MXCSR's semantics. Optimisations of the
reference that MSVC may make (keeping a value in a register, computing a sub-expression once) do not change
results under `/fp:precise`, as ER-143 relied on (spike 25.3). Re-association, contraction and reordering are what
would change them, and the kernel does none of them.

### 4.2 SF and HF

- **SF (soft float, the reference path).** binary32 and binary64 add, sub, mul and div, compares,
  int <-> float conversions, float <-> double, truncating conversions and floorf / ceilf (exact functions;
  `floorf`, `ceilf` and `lroundf` are imported from `api-ms-win-crt-math`, read with `dumpbin /imports` on
  `er142_gs_replay.exe`). Each takes the RC / FTZ / DAZ bits as arguments. Only integer instructions are used: 24- or
  53-bit significands, guard / round / sticky bits, the four rounding modes, gradual underflow, DAZ / FTZ, SSE's NaN
  rules (the first operand's NaN quieted, the default NaN 0xFFC00000 for invalid operations) and the integer
  indefinite. No library is copied. Berkeley SoftFloat (BSD-3) is a known reference, but the test oracle is the
  host CPU itself (section 6.1).
- **HF (hardware float, the speed path).** The same kernel source with the operations mapped to native fp32 / fp64
  under two pipeline variants (`RoundingModeRTZ` and `RoundingModeRTE` execution modes), with
  `SignedZeroInfNanPreserve` and `NoContraction` on every operation. That leaves four gaps, each closed:
  1. *Division*: candidate quotient from `a / b`, then correct rounding by an exact fp64 residual check of the
     candidate and its neighbours. The product of two binary32 values is exact in binary64, and the difference
     with the dividend is exact (Sterbenz). The reference's double operations (z) are ordinary fp64 add / mul,
     which are correctly rounded.
  2. *Denormals*: a host-side range guard. If any float input of the primitive (vertex s, t, q, x, y, z, and the
     values derived on the host) is non-finite, or non-zero and below 2^-60 or above 2^60 in magnitude, the
     primitive takes SF. The thresholds are a proposal to be proven in ER-144f by bounding every intermediate of the
     kernel. HF also requires RC in {nearest, zero} and FTZ = DAZ = 0, otherwise SF.
  3. *Rounding modes*: one pass has one RC (section 5.1). The census finds 0-3 RC changes inside a pass per frame,
     so the extra pass breaks are few.
  4. *Conversions*: written out as in section 4.4.
  HF is proven equal to SF (section 6.1), not trusted.
- **Why both.** SF is exact on any GPU and driver, needs no float-controls support and is the only path that can
  emulate denormals, FTZ / DAZ and RU / RD. Its cost is about 4-5 thousand integer instructions per covered,
  textured, bilinear, fogged pixel (about 100 binary32 operations, 35 conversions and 6 binary64 operations per
  pixel, counted from `Er143DrawTriangle` and `Er143Sample`, at roughly 30-40 / 12 / 100 instructions each:
  Unconfirmed). That is fine for logos, menus and movies but heavy for the beach and the cutscene on an RTX 3050
  (section 7). HF costs a few hundred instructions per pixel.

### 4.3 The rules, one by one

Each row is a rule the Software renderer applies, where it is in the code, how the kernel does it, and whether the
game exercises it (census). "Same" means the same expression on the same operands in the same order, through SF /
HF arithmetic.

| # | Rule (Software code) | Kernel | Game uses |
|---|---|---|---|
| 1 | Vertex x, y as float k / 16, z as double, fog, q = 1 when 0 (frontend `writeRegisterPacked` / `writeRegisterUnlocked`, gs_frontend.cpp:1120-1475) | done on the CPU by the frontend in both modes; the batch carries the floats bit for bit | yes |
| 2 | Offset: ofx = OFX >> 4 (integer), fx = x - (float)ofx (er143_gs_raster.inl:565-573) | same (the subtraction is exact for these ranges, still done as a float op) | yes |
| 3 | Bounding box: floorf(min) / ceilf(max), clamped to the scissor (:575-583) | host side, same functions (exact) | yes |
| 4 | Area: denom = (fy1 - fy2)(fx0 - fx2) + (fx2 - fx1)(fy0 - fy2); \|denom\| < 0.001 drops the triangle (:585-587) | host side, same operations under the primitive's MXCSR (the host runs this on the same CPU with the same MXCSR record, or SF; either is exact) | yes (1-74 drops per frame) |
| 5 | Winding +-1, invAbsDenom = 1 / \|denom\| (:589-590) | host side | yes |
| 6 | Pixel centre px = x + 0.5, py = y + 0.5; row factors e0y(py - fy2), e1y(py - fy2) (:613-618) | same, per pixel and row | yes |
| 7 | Weights w0 = ((e0x dx + row0) winding) invAbsDenom, w1 the same, w2 = 1 - w0 - w1 (:620-627) | same operations, same order | yes |
| 8 | Coverage: skip if w0 or w1 or w2 < -1e-4 (:629; a top-left rule does not exist here) | same compare | yes |
| 9 | ER-270 exact constant (patch 24, default on): equal vertex values used as they are (:601-611) | same flags, computed on the host; both settings of the switch | yes (default) |
| 10 | z = v0.z w0 + v1.z w1 + v2.z w2 in double (float weights widened), written as (u32)(z + 0.5) (:632, :687) | binary64 operations, explicit conversion (section 4.4) | yes |
| 11 | IIP colour: (int)(r0 w0 + r1 w1 + r2 w2) then clampU8; flat: vertex 2's colour (:635-648) | same | yes |
| 12 | Fog: (int)(f0 w0 + ...) clampU8 (:686) | same | yes |
| 13 | UV (FST): (uint16_t)(u0 w0 + u1 w1 + u2 w2) (:654-661) | same, with the uint16 conversion of section 4.4 | not on triangles (movies use FST sprites) |
| 14 | STQ: s, t, q interpolated with the weights; invQ = 1 / fabsQ(q) (\|q\| <= 1e-8 gives 1); texUf = s x invQ x texW (two multiplies, left to right) (:662-669, :529-534) | same; the division is exact (SF, or HF with the residual check) | yes |
| 15 | Nearest: (int)texUf, (int)texVf (:536-537) | truncating conversion | yes (logo, menus) |
| 16 | Bilinear: sampleU = texUf - 0.5, u0 = (int)floorf, fx = sampleU - (float)u0; taps c00, c10, c01, c11 in that order (:539-552) | same, the same tap order (it matters for the page cache) | yes |
| 17 | Lerp per channel: c00 + (c10 - c00) fx, the same for the bottom row, top + (bottom - top) fy, then truncated + (fraction >= 0.5), saturated to 0-255 (`er143Lerp4`, :212-235; ER-104's rounding) | same per channel | yes |
| 18 | Wrap: REPEAT `& (size - 1)`, CLAMP, REGION_CLAMP, REGION_REPEAT `(c & min) \| max` (`wrapTextureCoordinate`, gs_cpu_backend.cpp:106-125) | integer, same | REPEAT, CLAMP |
| 19 | Texel read through the texture page cache (`er143ReadTexel`, :168-206) | VRAM read, plus the page-cache rule of section 4.5 | yes |
| 20 | Texel to RGBA: CT32 as is, CT24 / CT16 through `applyTexa` and `Rgba5551ToRgba8888`; indexed through `LookupCLUT` (gs_cpu_backend.cpp:54-82, :1149-1190) | integer, same | CT32, T8, T4 |
| 21 | Texture function: MODULATE (t x v) >> 7 clamped, DECAL, HIGHLIGHT, HIGHLIGHT2, TCC (`combineTexture`, :230-278) | integer, same | MODULATE, DECAL |
| 22 | Sprite: corners (int)x - ofx; ER-200's mirror when x0 > x1; span = max(1, x1 - x0); last pixel x0 + span - 1; reject if fully outside the scissor; clamp; z = (u32)v1.z; colour and fog of vertex 1 (:694-733) | host side for the rectangle; the kernel does the rest | yes |
| 23 | Sprite texture: FST u = (float)(u >> 4); STQ u = (s / q0) x texW; per column tx = ((x - X0) + 0.5) / spriteW, texUf = u0 + (u1 - u0) tx; FST fixed = (int)(texUf x 16 + 0.5) clamped to 0-0xFFFF; STQ s = texUf / texW, then Sample again multiplies by 1 / 1 and texW (:741-826) | same operations per column and row (ER-143 computes them once per column / row: same values) | yes |
| 24 | Scissor test per pixel (`Er143Pixel`, :294) | same | yes |
| 25 | Fog apply: (fog x c) >> 8 + ((255 - fog) x fogcol) >> 8 (:297-308) | integer | yes |
| 26 | Alpha test ATST 0-7, AREF; AFAIL KEEP / FB_ONLY / ZB_ONLY / RGB_ONLY (RGB_ONLY only for CT32) (`passesAlphaTest`, `classifyAlphaTest`, gs_cpu_backend.cpp:127-198) | integer | LESS, NEVER; KEEP, FB_ONLY |
| 27 | Depth: ZTE = 0 means ALWAYS and no Z write (ER-030); GEQUAL / GREATER compare the full z with the stored value of the Z psm (z is not masked to the format first); Z write only when the test is on and ZMSK clear (:315, :358-394) | same, including the unmasked compare | Z24, Z32; GREATER, ALWAYS |
| 28 | Frame read when DATE, FBMSK, ABE or RGB_ONLY needs it; 16-bit frames widened by `Rgba5551ToRgba8888`; CT24 destination alpha 0x80 (:319-353) | same | CT32 only |
| 29 | DATE on bit 31 (CT32) or 15 (CT16); always passes on CT24 (`passesDestinationAlphaTest`, gs_cpu_backend.cpp:200-220) | same | not used |
| 30 | Blend: ((A - B) x C >> 7) + D per channel, clampU8 (COLCLAMP is ignored: it always clamps); C from As, Ad or FIX; PABE skips it when As < 0x80 (:402-438) | integer | five equations, no PABE |
| 31 | FBA ORs 0x80 into alpha (not CT24); FBMSK merge; RGB_ONLY keeps destination alpha; 16-bit pack `Rgba8888ToRgba5551` (alpha >> 7) (:440-460) | integer | none of the three |
| 32 | Frame write through the frame psm's `Write` (C24 RMW), Z write through the Z psm's (Z24 RMW, Z16 truncates) (:462-496) | same addressing and RMW | CT32, Z24, Z32 |
| 33 | Lines: Bresenham with t = step / totalSteps, z double, colour and fog lerps, (u32)z (`DrawLine`, gs_cpu_backend.cpp:1563-1628); points: (int)x - ofx, (u32)z (:961-969) | ordered path (section 5.3), same arithmetic | not used |
| 34 | Frame formats outside ER-143 (Z or texture psm as a frame) through `WritePixel` and the psm function tables (:975-1147) | generic per-psm read / write | not used |

Rules the Software renderer does **not** apply, so Hardware does not either: dithering (DTHE / DIMX), COLCLAMP = 0
(wrap), SCANMSK, AA1, mipmapping and LOD (MXL, the MMIN mip modes, MIPTBP; level 0 only, bilinear when
MMAG = 1, MMIN = 1 or MMIN bit 2), TEX1 K / L, the GS DDA's fixed-point interpolation and its top-left fill rule.
That the game uses mipmapping, AA1 and COLCLAMP = 0 is a fidelity finding for a later accuracy card (open question
Q7), not a Hardware question.

### 4.4 Conversions (as MSVC compiles them; build card ER-144a confirms each from the disassembly)

| Expression | Reference behaviour (x86 SSE2) | Kernel |
|---|---|---|
| `static_cast<int>(float)` | `cvttss2si`: truncate; NaN or out of range gives 0x80000000 | explicit: truncate in range, else INT_MIN |
| `static_cast<uint16_t>(float)` (UV, rule 13) | MSVC: `cvttss2si` to 32 bits, then the low 16 bits (**Unconfirmed**, read the code generation) | the same two steps |
| `static_cast<u32>(double)` (z, rules 10 and 22) | MSVC x64: `cvttsd2si` with a 64-bit destination, then the low 32 bits; NaN or beyond +-2^63 gives 0x8000000000000000, low half 0 (**Unconfirmed**) | the same two steps |
| `static_cast<float>(int / uint8 / uint16)` | `cvtsi2ss`: exact below 2^24 (all uses here); otherwise rounds by RC | SF convert (RC-aware) |
| `float` to `double` | exact | exact |
| `floorf` / `ceilf` / `fabsf` | CRT imports, exact functions (`fabs` may be inlined as a bit mask) | exact integer implementations |
| `lroundf` (only with `PS2X_SPEEDUPS=0`) | CRT: round half away from zero | the same, or ER-104's inline form, which equals it after clampU8 (spike 17.3) |

ER-272's sampler named `expf` inside the triangle path. No GS source calls `exp` (grep). The most likely reading is
the CRT's `floorf` / `ceilf` attributed to a nearby export of the CRT DLL, which has no symbols here
(**Unconfirmed**). ER-144a's disassembly inventory settles it.

### 4.5 The texture page cache, exactly

`TexturePageCache` (`gs_texture_page_cache.h`) holds one 8 KiB page copy. A read of another page misses and takes a
fresh copy (ER-143 defers the `memcpy` until the page is written, which gives the same bytes). TEXFLUSH and resets
invalidate it. Texel reads (`er143ReadTexel`) and CLUT loads (`ReadTextureVramUnlocked`) both go through it. A read
returns the copy's bytes, which differ from local memory only if the cached page was written after it was copied
and before any miss.

**What follows for one primitive with no feedback** (it writes none of the pages it reads). Let P0 be the cached
page when the primitive starts, C0 its copy, and k the index, in the reference's read order, of the primitive's
first read of a page other than P0. The read order is rows top to bottom, pixels left to right, only covered
pixels, taps c00, c10, c01, c11. Reads 0 to k-1 hit P0 and return C0. Every later read returns local memory as it
was when the primitive started: after a miss, a return to P0 is another miss, and nothing the primitive writes is
read. After the primitive, the cache holds the page of its last read with a copy equal to local memory, unless
there was no miss (k = every read), in which case P0 and C0 stay. CLUT loads follow the same rule with their entry
order. TEXFLUSH sets "no page".

**Hardware's model.**
- Per pass (section 5.1) the GPU keeps a **cache record**: page id plus an 8 KiB snapshot. At the end of each pass
  a small kernel sets it from the pass's last cache event. That is the last textured primitive with at least one
  read, whose last-read page the raster kernel reports with one 64-bit `atomicMax` per tile of
  (primitive index, read index, page). It can also be a CLUT load (computed on the host) or a TEXFLUSH. The kernel
  then copies that page into the snapshot. Inside a pass no read page is written (section 5.3), so the copy equals
  the copy the reference took at the miss.
- Stale reads can only affect the leading reads of the first cache event of a pass. The host knows a conservative
  set of pages that may be the cached one (the last cache event's read pages) and which of them may have been
  written since (page sets of later writes). Only when the next pass's first cache event reads such a page does the
  host turn on the **stale lead**. A pre-pass kernel finds k for that event (an `atomicMin` of read indices whose
  page is not P0), and the raster pass serves reads below k from the snapshot. If there is no miss at all, it moves
  on to the next event. A CLUT load's k is computed on the host (its addresses follow from the registers).
- `SaveCaptureState` writes page base and bytes from the record: the snapshot if it is stale, else local memory.
  That is the same choice the reference's `SaveCaptureState` makes (gs_cpu_backend.cpp:789).
- Primitives with feedback, and anything the tracker cannot prove, take the ordered path (section 5.3), which runs
  the reference's read order literally, including misses.

**Evidence.** The conservative page model (`er144_census.py`) finds no primitive at risk in 12 of the 13 captures.
In the FromSoftware logo it flags 319 events: T8 strips 1,024 x 64 re-uploaded into the same pages with no
TEXFLUSH (the logo capture has none). An exact float32 probe of those sprites (`probe_logo.py`: the sprite's STQ
expressions in round-to-nearest, which is exact via binary64 for these operations) shows that every sprite's first
read is on page 210 while the cache holds page 214 (each row crosses pages 210-214). So the first read always
misses, and **no stale read happens in any of the 13 captures**. The stale lead is therefore a correctness
mechanism that these scenes never pay for. Build card ER-144a counts real stale reads (cache byte differs from
local memory) with an instrumented replay to confirm the 0.
**As built (ER-305, Thu 3 Dec 2026):** the host keeps a stale set (the pages the record can be on while stale: a write
adds the written pages it may be on; a CLUT load, which reads every entry, narrows the possible pages to its own and the
stale set to those of them it held), and a primitive or CLUT load is a lead candidate only if its pages meet it. Gameplay's
stale-check passes went from 18-94 per capture to 0 and its cache-order breaks from 17-74 to 1; hardware-float passes
may hold 256 boxes on a block (spike 43).

## 5. Ordering and parallelism (item 4)

### 5.1 Passes

A **pass** is a run of consecutive draw primitives with one frame / Z target (FBP, FBW, frame psm, and ZBP / Z psm
when Z is read or written) and, on the HF path, one rounding mode. The host (GS thread) closes a pass when:

| Pass break | Why | Census (per capture) |
|---|---|---|
| frame / Z target changes | a tile maps to one target | 0-3 in gameplay, 34 in the logo |
| a primitive samples a page written earlier in the pass (RAW) | the tile order is not GS order across tiles | **0 everywhere** |
| a primitive writes a page sampled earlier in the pass (WAR) | the same | **0 everywhere** |
| an upload / copy touches a page read or written in the pass | uploads are ordered commands | 0-10 in gameplay, 121 in menu 2, 265 in the logo |
| CLUT source page written in the pass | the CLUT kernel reads local memory | 0 |
| local-to-host, latch, readback, reset, capture | sync points | 1 readback per gameplay frame; one per latch |
| RC changes (HF only) | one execution mode per pipeline | 0-3 |

Totals: 4-20 passes per gameplay or in-game-menu frame, 124 in menu 2, 34-40 for the movies (one per latch), 357
for the FromSoftware logo (57 latches). Uploads and CLUT loads do not close a pass unless they touch its pages.
They run before the pass's raster work only when that changes no read, which the page check guarantees.

### 5.2 Binning and the raster kernel

- **Setup on the host**: per primitive the host computes the clipped rectangle, drops triangles by the
  \|denom\| < 0.001 rule, culls those with an empty rectangle (47-74% of the triangles in the gameplay
  captures are fully outside the scissor), computes winding, invAbsDenom, the row-independent factors, the ER-270
  flags, the page sets and the HF range guard, and writes a compact primitive record plus a state index. Draw
  states repeat for thousands of primitives, so states are deduplicated against the previous one. A memory compare
  costs about 20 ns (Unconfirmed).
- **Binning on the GPU**: tiles of 32 x 32 pixels in the target's x / y. Per tile, the primitive list is a
  bitmask over the pass's primitive indices, so iteration is in index order, as in paraLLEl-RDP / GS. A coarse pass
  marks tiles from the rectangles, and a fine pass tests triangle edges per 8 x 8 block with the **same float edge
  expressions** (SF / HF). This is only a culling hint: a block skipped by mistake would be a bug, so the fine test
  is conservative (it keeps a block whenever any pixel centre could pass the -1e-4 rule, using the same operations;
  ER-144d proves it with the fuzzer). The final per-pixel test is always rule 8.
- **Raster**: one workgroup per tile (32 x 32 = 1,024 threads; or 256 threads with 4 pixels each). Each thread owns
  one pixel and loops over the tile's primitives in index order, evaluating rules 6-32 for its pixel. A pixel's frame
  and Z values can stay in registers for the whole pass, loaded at the start and stored at the end, because no other
  pixel of the pass touches those bytes (section 5.3). Writes keep their RMW masks.
  *Built (ER-279 / ER-281 / ER-324, spikes 38, 39, 47):* one workgroup per 16 x 16 quarter of a tile, a list of primitive
  indices per tile (not a bitmask), no fine block test. ER-324: a subgroup reads the list a subgroup-width at a time and
  draws only the entries whose box meets its own pixels (a ballot); keeping frame / Z in registers measured slower (the
  shader is at the compiler's 128-register cap and spills; pixels meet 1-3 primitives in a pass).
- Per-pixel work is independent of every other pixel except through memory, and the pass rules exclude that. So the
  order of tiles and threads cannot change a result. Within one pixel, primitive order is kept.

### 5.3 The page tracker and the ordered path

The tracker is a host-side page table (512 pages of 8 KiB) holding, for the current pass, pages read (textures,
CLUT sources), pages written (frame, Z, clears, transfers) and the cache model of section 4.5. It works from the
same page formula as section 3.1. Page sets are conservative (a superset), and a superset can only add pass breaks,
never remove one. It also refuses the tile path for a primitive that would break pixel ownership:

| Case | Detected by | Then |
|---|---|---|
| Feedback: texture pages intersect its own frame / Z pages | page sets | ordered path |
| Frame / Z alias: frame pages intersect Z pages | page sets | ordered path |
| Self-alias: pixels at x >= FBW x 64 (they map into the next page row), or a buffer crossing the 4 MiB wrap | rectangle against FBW, and the page span | ordered path |
| Lines, points, frame formats outside the tile kernel | prim type, psm | ordered path |

The census found none of the first three. A primitive's Z pages count only when Z is read (ZTST GEQUAL / GREATER)
or written (ZTE with ZMSK 0): ZTE with ZTST ALWAYS and ZMSK 1 touches no Z byte (ER-304, after the menus' full-screen
sprite, whose texture is its own unused Z area, was refused as feedback; spike 42). The **ordered path** is one workgroup that runs the primitive's pixels
literally in the reference's loop order, with the page cache as the reference has it (miss, copy, deferred
settle). It is slow (one primitive at a time) but exact, and the check mode names it in its counters.

Ordering across commands: a pass's raster work, the uploads, CLUT loads, copies, clears and readbacks are recorded
into one command buffer in stream order, with a pipeline barrier between dependent commands (memory barriers
inside the 4 MiB buffer are cheap). The page tracker decides which commands can run without waiting on each other.

### 5.4 On the GS thread

- The ER-141 ring stays as it is. Its worker calls the GPU backend instead of the CPU backend, in the same order,
  with the same MXCSR records (`er141_gs_thread.h`). The backend records commands into a frame-sized command buffer
  and submits it at a readback (local-to-host, latch snapshot, `ReadVram`, state save, capture), at a VBlank tick
  record, or every N passes / M primitives (proposal: 2,000 primitives), so the GPU starts early. It uses
  timeline-semaphore values per readback, waited only by the thread that needs that readback.
  `SupportsWorkerThread` = true, `PredictClearFramebuffer` = the CPU backend's static rule, `PresentFromSnapshot`
  as in section 3.9.
- **Latency against 16.7 ms**: the game reads back once per frame, early in the frame (section 3.5). The wait is
  the GPU time still queued before it, mostly the previous frame's tail, plus a fence round trip (submit and wake:
  about 0.1-0.3 ms, Unconfirmed). The presenter waits for its snapshot the same way. Nothing makes the game thread
  wait for the whole GPU frame unless the GPU is behind.
- **Selection**: `PS2X_GS_RENDERER` = `software` (default) / `hardware` (proposal). The backend is chosen in the
  `GS` constructor and `setRasterBackend` (gs_frontend.cpp:155, :1932). If Vulkan or a required feature is missing,
  or the start-up self-test fails (section 6.1), it logs the reason and uses Software. `PS2X_GS_HW_ARITH` = `sf` /
  `hf` (default `hf` once proven). The replay tool takes the same switches.

## 6. Proof (item 5)

### 6.1 The chain

1. **Soft float against the CPU** (ER-144a, CPU only): each SF operation compared with the host's own SSE result
   under each MXCSR setting (RC x FTZ x DAZ). Exhaustive where feasible: every binary32 against a set of
   operands, every conversion input. Billions of random pairs plus edge sets (zeros, subnormals, extremes, NaN, Inf,
   halfway cases).
2. **Shared kernel on the CPU against Software** (ER-144a): a diagnostic backend that draws with the shared kernel
   (SF) on the CPU, compared with `GSCpuBackend` over every capture (end VRAM, presented frames, state) and by a
   random-primitive fuzzer (random state, formats and vertices, both rounding modes, compared after each primitive).
   This proves the kernel's logic before any GPU code exists.
3. **GPU against the same kernel on the CPU** (ER-144c): the same source on both sides. Any difference is a
   compiler, driver or layout issue, isolated from logic.
4. **HF against SF** (ER-144f): the fuzzer and all captures, both paths.
5. **Replay matrix** (every card): `er142_gs_replay` over every capture on `E:\Claude\Project Ringsmith\captures\gs`,
   Software and Hardware, `PS2X_GS_THREAD` 0 / 1, sprite fix 1 / 0. Each must reach the same end-VRAM SHA-256 and
   the same presented-frames digest as Software's own reference for that setting. `er177_gs_diff.py` names the first
   differing op record when two captures differ.
6. **Cross replays**: captures made live in Hardware mode replay through Software to their live results, and the
   other way round. This is the ER-141 method (spike 23.2), and it works because Hardware writes the "CPU1" state.
7. **Live check mode** (ER-144e): `PS2X_GS_RENDERER=hardware PS2X_GS_THREAD=check`. ER-141's shadow (Software,
   synchronous) is compared at every presented frame and readback (local memory, state blob field by field,
   returned values, frame pixels; gs_frontend.cpp:2503-2533). A batch mode (`PS2X_GS_HW_CHECK=pass`, proposal)
   compares after every pass and names the first differing primitive (pixel, its state, both values) for diagnosis.
8. **Start-up self-test**: a few hundred fixed synthetic primitives drawn on the GPU and by the CPU kernel at start.
   Hardware refuses to run if any byte differs. This guards against driver updates and other GPUs.

### 6.2 Captures to add

The existing 13 lack the title screen, the save room, the NEWGAME cutscene (all three parts ER-272 timed), the
beach's later view, the pause menu's Options screen and the memory-card load screen. ER-144a's capture run takes
them with the current exe (`PS2X_GS_CAPTURE`, F9; LuciDin drives, as a run table). Format-2 captures (ER-255)
stay outside the matrix until the tools read them.

### 6.3 Done criteria (for the build as a whole)

- 0 differences in the replay matrix over the 13 captures plus the new ones (boot logos Agetec / FromSoftware, FMV,
  title, in-game and pause menus, save room, cave corridor, beach both views, NEWGAME cutscene parts), SF and HF.
- Live check mode, Hardware against Software, 0 mismatches over LuciDin's route: boot, logos, FMV, title, CONTINUE,
  save room, corridor with camera turns, beach, NEWGAME cutscene, pause menu Options. Padding-only state
  differences are counted separately, as ER-141 does.
- Cross replays equal in both directions on at least two live captures per mode.
- Ordered-path and stale-lead use reported by counters, with every use checked equal.
- Speed measured live (section 7) and recorded in `docs/recomp_spike.md`.

## 7. Expected speed (item 6; every figure is an estimate, **Unconfirmed**)

GS-thread ms per frame today (ER-272, spike 32.2) against the Hardware estimate:

| Scene | GS thread now (rasteriser) | Hardware: GS-thread host work | GPU per frame, HF / SF | Wait at the per-frame readback |
|---|---|---|---|---|
| Save room | 12.4 (12.2) | about 1-2 ms | 0.5-1 / 2-5 ms | about 0.1-1 ms |
| Cave corridor | 20.2 (19.6) | about 1.5-3 ms | 0.5-1.5 / 3-8 ms | about 0.1-1.5 ms |
| Beach, first view / later view | 24.1 (22.6) / 36.6 (34.4) | about 2-4 ms | 1-2 / 5-12 ms | about 0.1-2 ms |
| NEWGAME cutscene, heavier part | 52.1 (49.3) | about 2-4 ms | 1-3 / 8-20 ms (pixel load not captured yet) | about 0.1-3 ms |
| FromSoftware logo (per latch) | about 210 ms replay over 57 latches (ER-253), about 3.7 ms per latch | about 0.5 ms (6 uploads, 7 sprites per latch) | 0.3 / 1-3 ms | - |

How the estimates were made:
- **Host work**: about 50-150 ns per submitted primitive for state dedup, record writing and page sets (no
  rasterising; fully clipped triangles are dropped first), times 7-23 K primitives, plus uploads and per-pass
  overhead.
- **GPU work**: covered pixels from the census (0.6-1.1 M estimated per gameplay frame) times the per-pixel
  instruction counts of section 4.2. Small triangles fill warps poorly, so the estimate assumes 2-3 times the warp
  evaluations of a perfect fill. Throughput uses the RTX 3050's public figures (20 SMs, about 1.8 GHz, INT32 at half
  the FP32 rate), not a measurement. Memory traffic (4 taps of a 4 MiB buffer that partly fits the 2 MiB L2,
  swizzle tables) is not modelled.
- **Uploads / readbacks**: gameplay uploads are small (10-20 K pixels), the per-frame local-to-host read is
  128 bytes, and the presenter's page snapshot is about 1.1 MiB per latch over PCIe (about 0.1-0.2 ms).

What it means: with Hardware the GS thread stops being a bound in every scene ER-272 timed. The frame becomes the
game thread (25-54 ms today), which is ER-260's lever. On SF alone, the heavy scenes may still need more than
16.7 ms of GPU time on this GPU, which is why HF is in the plan and why the SF / HF split exists.

**ER-252 or ER-144.** ER-252 (four CPU band workers) was estimated at 2-3x on the rasteriser (spike 32.3): corridor
19.6 to about 7-10 ms and beach later view 34.4 to about 12-17 ms, but the cutscene's heavier part only 49.3 to
about 17-25 ms, still above 16.7. It costs four host cores while the game thread needs its own. It also needs the
same page tracker (render-to-texture barriers) and the texture page cache's sequential state (section 4.5) that this
design specifies. **Recommendation: build ER-144 and park ER-252.** ER-144 covers every timed scene and leaves the
CPU free. ER-252 only becomes worth doing if LuciDin wants the Software default itself at 60 FPS without a GPU
(Q1), or if a machine without Vulkan 1.3 must run fast. In that case it should reuse ER-144's page tracker module.

## 8. Relation to later work (item 7)

- **Internal resolution (ER-218).** It cannot be exact: at k x resolution there are more pixel centres, so coverage,
  interpolated values, texel coordinates of render targets and every byte the game can read back differ. The
  design keeps it out of guest-visible state. Native local memory stays the authoritative, exact copy (every
  readback, local-to-local copy, CLUT load, capture and check uses it). An EX layer draws the same primitive stream
  a second time into k x shadow colour / Z images per frame-buffer page range. When a primitive samples a page
  that has a shadow, it reads the shadow (render-to-texture at high resolution), else native. The presenter shows
  the shadow. Because no guest-visible value comes from the shadow, game logic is unchanged. That property needs
  its own proof (Unconfirmed until built). Known pitfalls to design for in ER-218: half-pixel offsets at k x,
  sprite seams, post-processing that copies the frame buffer through local-to-local transfers or reads it as a
  texture, and the -1e-4 coverage epsilon, which is in native units. This is paraLLEl-GS's shape too (section 9).
  ER-218 should follow ER-144e.
- **A classic GPU-pipeline Hardware mode** (rasterising with the GPU's fixed function, like PCSX2's hardware
  renderers) would be an EX extra at most. It cannot be made exact (fixed-function rasterisation and interpolation
  are not specified to the bit), it brings the hardware-renderer pitfalls the ER-144 row lists, and with the compute
  renderer in place it adds nothing the game needs. Not proposed.
- **The presenter (ER-145 / ER-219 shake).** Presented frames come from the same `Er145PresentFromSnapshot`
  conversion in both modes (section 3.9), so ER-219's fixes (the movie field rule, `sceGsSyncV`'s field) apply to
  both unchanged. If the conversion later moves to the GPU, it joins the lockstep rule (section 1.4).

## 9. Precedents (item 8)

Checked Sat 28 Nov 2026 through a fetch helper. Robots.txt first: `themaister.net/robots.txt` returned 404 (no
rules), and `github.com/robots.txt` disallows `/tree/`, `/raw/`, `/blame/` and similar for ClaudeBot / Claude-User
and `*`, but not repository root or blob pages. tcrf.net was not used. Pages read: the two GitHub repository pages,
parallel-gs's licence file and the July 2024 blog post.

| | paraLLEl-RDP | paraLLEl-GS |
|---|---|---|
| What | Vulkan compute emulation of the N64 RDP (Themaister, i.e. Hans-Kristian Arntzen) | Vulkan compute emulation of the PS2 GS (Arntzen-Software, 2024; per search results used by the libretro LRPS2 core and, experimentally, PCSX2: not read in detail) |
| Licence | MIT (repository README and sidebar) | **LGPL-3.0+** (`COPYING.LGPLv3`; the README says dual licensing may be possible) |
| Exactness | aims to be bit-exact with the Angrylion-Plus software renderer, proven by about 150 fuzz tests in a conformance suite plus dump validation | **not bit-exact**: float barycentrics with a custom reciprocal, float Z; the README says it does not aim for hardware bit accuracy on varying interpolation; tested with GS dumps, not against a reference renderer |
| Design ideas this design takes | a conformance suite that compares against a CPU reference renderer bit for bit; fuzzing | tile binning with ordered per-tile primitive lists (32 x 32 coarse tiles, 64 K primitives per pass), a page tracker on 8 KiB pages for render-to-texture / copy / CLUT hazards, CLUT snapshots in a 1,024-entry ring, a VRAM storage buffer, per-page sync for host access, supersampling as a separate shadow (for ER-218) |
| What it does that we must not | - | ignores TEXFLUSH and has no texture page cache; treats some hazards approximately (its blog calls one case questionable); interpolates in its own float scheme. Each of these would break bit-identity with our Software renderer |

**Reuse.** The default holds: learn from them and write our own. Copying paraLLEl-GS code into a GPL-3.0 project
is allowed by LGPL-3.0's terms (LGPL code may be conveyed under the GPL), and paraLLEl-RDP's MIT code is compatible
too. Either still needs a licence check of the exact files and LuciDin's yes, and nothing in this design depends
on it. Their exactness approaches also differ from ours: neither reproduces x86 SSE float semantics, which is the
core of section 4.

## 10. Build plan (item 9)

All cards are Opus, high (Ultracode off), one recomp card at a time, after ER-260 releases the build slot.
Every card adds or revises a local patch with `patches/README.md`, writes a `docs/recomp_spike.md` section, and
keeps `PS2X_GS_RENDERER=software` as the default with the Software code untouched. Card letters are this document's
labels: the dispatcher assigns ER numbers.

| Card | What | Files | Done when |
|---|---|---|---|
| **ER-144a** Exactness groundwork (CPU only) | (1) MSVC disassembly inventory of every float / double operation and conversion in `Er143DrawTriangle`, `Er143DrawSprite`, `Er143Sample`, `DrawLine`, the point path (section 4.4's Unconfirmed rows); (2) the SF library and its tests against SSE (6.1 step 1); (3) the shared kernel header (C++ / GLSL subset) and a diagnostic CPU backend that draws with it, compared with Software over every capture and by the fuzzer (6.1 step 2); (4) an instrumented replay counting real stale page-cache reads, ordered-path triggers and pass breaks in C++ (exact numbers for 4.5 / 5.1); (5) a capture run of the missing scenes (6.2; LuciDin drives, run table) | `game_build` `src/lib/gs/gpu/` (new: `gs_softfloat.h`, `gs_exact_kernel.h`, a diagnostic backend), tests under `tools/recomp/`, Recomp `patches/` (a new patch) | SF equals SSE on every test; the kernel backend gives every capture's reference hashes; 0 fuzzer differences; stale-read count written down; new captures on E: |
| **ER-144b** Vulkan host and non-draw commands | device and queue bring-up (volk, Vulkan-Headers, glslang through FetchContent), the 4 MiB buffer, tables, staging rings, timeline semaphores; uploads (with the aliasing check), local-to-local (exact two-phase rule), local-to-host, clears, CLUT loads and versions, `ReadVram` / `WriteVram` / `SnapshotVram`, CPU1 `SaveCaptureState` / `LoadCaptureState`, presenter snapshot (3.9); draws through the ordered path only (correct, slow); `PS2X_GS_RENDERER`; the two frontend casts of 3.9 generalised | `game_build` `src/lib/gs/gpu/` (`gs_gpu_backend.*`, `vk_*`), `shaders/gs/`, `CMakeLists.txt`, `gs_frontend.cpp` (selection, ER-145 sites), Recomp `patches/` | the replay matrix equal for menus, movies and logos in Hardware mode (gameplay too, slowly); start-up self-test in place |
| **ER-144c** The exact pixel kernel on the GPU | the shared kernel compiled for the GPU (SF): triangles and sprites, every psm and test of section 4.3, CLUT, bilinear, fog, blend; one dispatch per primitive (no binning yet) | `shaders/gs/`, `gs_exact_kernel.h`, the backend | GPU equals CPU kernel on the fuzzer; the replay matrix equal for every capture |
| **ER-144d** Passes, binning, page tracker, page cache | the pass model (5.1), tile binning and the raster kernel (5.2), the page tracker and ordered-path routing (5.3), cache records and the stale lead (4.5); counters | backend, `shaders/gs/` | the replay matrix equal; ordered-path / stale-lead counters as predicted; GPU ms measured on every capture |
| **ER-144e** GS-thread integration and live proof | submission batching, fences, readback waits (5.4), check mode on the live game (6.1 step 7), cross replays, live speed (in-run A/B like ER-143); LuciDin drives the runs | `er141_gs_thread.cpp`, backend, run scripts | 0 mismatches live over the route of 6.3; speed in the spike section |
| **ER-144f** HF path and latency (optional, measured need) | HF arithmetic with the range guard and exact division (4.2), proven equal to SF; dual residency for local-to-host (3.5); optionally GL interop for presenting; Hardware / Software in an options UI if the port has one by then | shaders, backend, presenter | HF equals SF on the fuzzer and every capture; live check 0 mismatches; speed measured |

**What could fan out on a Thursday / Friday with Ultracode**: after ER-144c, an audit of the shared kernel against
the Software code, one reviewer per rule group of section 4.3 (setup and coverage; attributes and conversions;
texture sampling, wrap and CLUT; tests, blend and writes; transfers and presenter; page cache). Each compares the
expressions operation by operation and reports any reordering. That is 6 agents, read-only, one batch. If an HF
range-guard proof (ER-144f) resists Opus, it is a judgement-heavy task for a Thursday / Friday Fable session. The
build cards themselves stay serial (one recomp card at a time).

**Risks, ranked**

1. **Float exactness** (rounding modes, division, conversions, subnormals, MSVC code generation, implicit
   promotions such as `v0.r * w0` and `v0.u * w0`). A single wrong operation order makes rare one-bit
   differences. Mitigation: SF by construction, the shared kernel proven on the CPU first, the disassembly
   inventory, fuzzing with both rounding modes, the replay matrix, check mode.
2. **The reference keeps changing** (ER-270's patch 24 during this card; ER-219 / ER-220 later). Mitigation: the
   lockstep rule and version stamp (1.4); check mode catches anything missed.
3. **A missed page dependency** (aliasing through FBW or the 4 MiB wrap, CT24 with T8H / T4HL / T4HH sharing
   words, copies). Mitigation: conservative page sets, the ordered path, check mode per pass.
4. **Texture page cache state** (4.5). Mitigation: the exact model, the instrumented count, the CPU1 state compared
   at every check.
5. **Sync latency** (the per-frame readback, latches) eats part of the gain. Mitigation: per-readback timeline
   values, early submission, dual residency.
6. **Drivers and GPUs**: only one NVIDIA GPU here (no AMD / Intel test); shader-compiler bugs in 64-bit integer
   code; driver updates; implicit layers. Mitigation: integer-only SF, the start-up self-test, logging the active
   layers.
7. **SF too slow for the heavy scenes on the RTX 3050** (section 7). Mitigation: HF (ER-144f), measured before it is
   built.
8. **Size**: six cards, a new subsystem (Vulkan bootstrap, shaders, tests). Mitigation: ER-144a delivers value on
   its own (the exact kernel, the stale-read count, the new captures), and every card keeps Software untouched.

## 11. Open questions (item 10)

| # | Question | What settles it |
|---|---|---|
| Q1 | Once Hardware is proven bit-identical, does it become the default (it then counts as As-Shipped), or does Software stay the default? This decides whether ER-252 matters | LuciDin's ruling |
| Q2 | How many real stale page-cache reads (cache byte differs from local memory) happen in the captures and live? 0 is predicted (4.5) | ER-144a's instrumented replay; later the counters in check mode. **Answered for the captures (ER-276, spike 35.4): 64 real stale reads, all in one sprite of the title screen and all before its first miss (the stale lead is needed); 0 in the other 28 captures; 0 in CLUT loads.** Live counts: still open (check mode) |
| Q3 | MSVC's exact code generation for each conversion (section 4.4), and the "expf" in ER-272's profile | ER-144a's disassembly inventory. **Answered (ER-276, spike 35.1, `tools/recomp/ER-276_float_inventory.md`): `cvttss2si r32` / `cvttsd2si r64` (low bits kept), real `divss` except `/ 16`, `floorf` / `ceilf` CRT calls (roundss), min / max as STL `minss` chains; the "expf" is the CRT's floorf / ceilf named by the nearest export (Unconfirmed reading)** |
| Q4 | The real GPU and host times (section 7) | ER-144c / d replay timings, ER-144e live |
| Q5 | Pixel load of the NEWGAME cutscene and the other uncaptured scenes | ER-144a's capture run (LuciDin drives). **Partly answered (ER-276, spike 35.5): 13 new captures (title, story, the cutscene's first minute, memory-card load, save room, beach, pause Options; 15-33 K primitives, 1.9-4.4 M texel reads in the cutscene frames); the cutscene's later minutes not captured** |
| Q6 | Can the HF range guard be proven (no subnormal intermediate for inputs inside the thresholds)? | ER-144f, written bound per rule; Fable on a Thursday / Friday if it resists |
| Q7 | Software ignores mipmapping (the game uses MXL 3 / 6 with trilinear MMIN), AA1 and COLCLAMP = 0, which real hardware applies. Should a fidelity card change Software (and so Hardware)? Not part of ER-144 | LuciDin's ruling; a PCSX2 comparison of the 3D textures at a distance |
| Q8 | Does the NVIDIA OpenGL driver offer `GL_EXT_memory_object_win32` for zero-copy presenting? | a read of the GL extension string (ER-144f) |
| Q9 | Any code reuse from paraLLEl-GS (LGPL-3.0+) or paraLLEl-RDP (MIT)? Default: none | LuciDin's yes, after a per-file licence check |
| Q10 | Does any implicit Vulkan layer on this machine (ReShade, RTSS, OBS, Overwolf, Steam) disturb a compute-only device? | ER-144b's first run (log the layers; `VK_LOADER_LAYERS_DISABLE` if needed) |
| Q11 | Hardware on other GPUs (AMD, Intel, older NVIDIA without RTZ) | not testable here; SF covers correctness, and the self-test refuses if anything differs |

## 12. Evidence, files, and what is not verified

**Read (code, as of Sat 28 Nov 2026):** `include/runtime/gs/gs_backend.h`, `gs_cpu_backend.h`, `gs_types.h`,
`gs_texture_page_cache.h`, `ps2_gs_memory.h` (page / block / column layouts, `Address`, `Write`), `er141_gs_thread.h`;
`src/lib/gs/gs_cpu_backend.cpp` (all draw, sample, CLUT, transfer, clear and state functions),
`er143_gs_raster.inl` (all), `gs_frontend.cpp` (GIF parsing, register writes, `vertexKick`, `buildDrawBatch`, the
ER-141 shadow and ER-145 presenter sites); `src/lib/ps2_runtime.cpp` (window, `UploadFrame`, main loop);
`ps2xRuntime/CMakeLists.txt` and `out/game/CMakeCache.txt`. Docs: Decomp `CLAUDE.md`, `docs/handoff.md` (top
paragraph, Decided, rows ER-139 to ER-145, ER-177, ER-207, ER-218 to ER-220, ER-252 to ER-273); Recomp `README.md`;
`docs/recomp_spike.md` 19, 21, 23-27, 32; `tools/recomp/ER-177_gs_diff.md` (through `er177_gs_diff.py`);
`docs/vu1_recomp_design.md` (as the model).

**Experiments (read-only, `C:\rs\recomp\work_er144`, outside git; the outputs hold game-derived numbers only, no
game data):** `er144_census.py` (the census; uses `tools/recomp/er177_gs_diff.py`'s capture reader), `run_all.sh`,
`agg.py`, `agg.txt` (the table of section 3.2), `out_*.txt` (one per capture), `probe_logo.py` (the logo's
first / last read pages), `dbg1.py` / `dbg2.py` (the context parse check and the transfer rectangles). Run with
`..\Decomp\.venv\Scripts\python.exe -I`. Machine facts: `vulkaninfo`, `Get-CimInstance Win32_VideoController`,
`dumpbin /imports` on `er142_gs_replay.exe`.

**Not verified / Unconfirmed:**
- The census is a model of the frontend written in Python, not the runtime. Its primitive counts, states and
  transfers follow the code paths read. Its **pixel counts are estimates** (sprite rectangles exact; triangles by
  area), its **texture page sets are estimates** (vertex texel box widened by one texel, the whole wrap region when
  in doubt), and its pass counts follow the proposed rules, not a built tracker. ER-144a replaces them with exact
  C++ counts.
- The logo probe samples one pixel in 16 x 8 for the page count and computes the first / last read exactly only
  for the sprite path's float32 expressions in round-to-nearest (via binary64). The logo runs under
  round-to-nearest (its MXCSR records).
- Every speed figure (section 7), the instruction counts per pixel (4.2), the fp64 rate and the GPU throughput
  figures (public specs, not measured), and the latency figures.
- MSVC code generation of the conversions (4.4), the `expf` reading, raylib's OpenGL version in this build, the GL
  interop extension, and the effect of the implicit layers.
- The HF range-guard thresholds (2^-60 / 2^60) are a proposal without a proof.
- No game, PCSX2 or GPU code was run; nothing in `game_build` was changed or built.
- Unofficial labels: SF, HF, pass, page tracker, cache record, stale lead, shared kernel, dual residency, ordered
  path, `GSGpuBackend`, `PS2X_GS_RENDERER`, `PS2X_GS_HW_ARITH`, `PS2X_GS_HW_CHECK`, ER-144a-f.
