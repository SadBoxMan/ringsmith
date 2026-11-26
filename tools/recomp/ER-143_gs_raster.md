# ER-143 local change to PS2Recomp: a faster CPU rasteriser with the same output (description only)

This file describes, in our own words, the eighteenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-143 on Wed 25 Nov 2026. It changes five runtime files and one runtime header, and adds one runtime file
(`er143_gs_raster.inl`, included at the end of `gs_cpu_backend.cpp`, so CMake is unchanged). The diff is
`patches/er143_gs_raster.patch` (working copy `C:\rs\recomp\patches\er143_gs_raster.patch`), made on top of patch 17.
Kind: speed-up, as-shipped path (every guest-visible result unchanged, proven); default on, `PS2X_GS_RASTER=0` runs
the original per-pixel code, `PS2X_GS_RASTER=check` compares the two live.

Findings, proofs and numbers: `docs/recomp_spike.md` section 25.

## What it does

The CPU GS backend drew every pixel through `WritePixel` and `SampleTexture`, which decode the whole draw state
(frame / Z / texture formats and bases, the alpha, depth and blend registers, wrap modes) and call through the psm
function tables (`ReadCT32`, `WriteZ24`, `ReadTexture` ...) for every pixel and every texel. The new path
(`GSCpuBackend::Er143Draw` and friends) takes the triangles and sprites it covers and draws them with the same
arithmetic, but repeats less of it:

- **Per-primitive setup.** The state is decoded once per primitive into `Er143Raster`. The per-pixel tests (scissor,
  fog, alpha test, destination alpha, depth, blend, PABE, FBA, FBMSK, RGB24 / RGBA16 handling) are WritePixel's own
  expressions, in the same order, on the same values (`Er143Pixel`). Triangles keep their per-pixel edge functions and
  interpolations; only the factors that do not depend on x are computed once per row. Sprites compute each column's
  texture U and each row's V once, with DrawSprite's expressions. Under MSVC's `/fp:precise` the same operations on
  the same operands give the same floats, whether written once or per pixel.
- **Inlined local-memory access.** Frame and Z reads call `GSMem::PixelStorageTraits<psm>::Read` with the same swizzle
  tables the `Read*` functions pass (`GSMem::PageTable<psm>()`, new, returns them); frame and Z writes
  (`er143WritePixel`) and texel reads (`er143ReadTexel`) are the bodies of `PixelStorageTraits<psm>::Write` / `Read`
  with one addition each (below). Each texture format gets its own instantiation of the sampler.
- **Decoded CLUT.** For indexed textures (T8, T4, T8H, T4HL, T4HH) the 256 results of `LookupCLUT` for the
  primitive's CPSM / CSM / CSA / PSM and TEXA are computed once and looked up per texel. They are rebuilt when the key
  changes or when `m_clut` may have changed (a generation counter bumped by `LoadClutUnlocked`, `ResetUnlocked` and
  `LoadCaptureState`).
- **Bilinear filtering in one SSE register.** `lerpChannel`'s three float steps (c00 + (c10 - c00) * fx, the same for
  the bottom pair, top + (bottom - top) * fy) run for the four channels at once: the same IEEE single-precision
  subtract / multiply / add per lane, under the same MXCSR. Rounding is ER-104's exact inline form (truncate, add one
  if the fraction is >= 0.5, clamp to 0..255 through two saturating packs), which ER-104 proved equal to
  `clampU8(lroundf(v))` for every float under both rounding modes; it is used with `PS2X_SPEEDUPS=0` too.
- **Deferred texture-page copy.** The backend's texture page cache (one 8 KiB page, invalidated only by TEXFLUSH and
  resets, so a stale page is real state; ER-142) copied the page at every miss. `TexturePageCache::ResolveLazy`
  (new) records the miss but does not copy: until something writes that page, the page in local memory is the copy.
  `er143WritePixel` checks each frame / Z write's byte address and makes the copy (`Settle`) before writing into that
  page; every other path makes it before touching local memory or the cache (`Settle` in `Initialize`,
  `ResetUnlocked`, `TextureFlush`, `ReadTextureVramUnlocked`, `WriteVramUnlocked`); `SaveCaptureState` stores the
  page from local memory while the copy is deferred. The copy therefore always holds the bytes the eager copy would
  have taken, the misses and stale reads are the same, and most pages are never copied. The texel reads keep their
  order (c00, c10, c01, c11, pixel by pixel), so the cache sees the same sequence of pages.

Not covered (they take the original code, unchanged): points, lines, line strips; frame formats other than CT32 /
CT24 / CT16 / CT16S; Z formats other than Z32 / Z24 / Z16 / Z16S when the primitive reads or writes Z; Z-format
textures.

## Switches

| `PS2X_GS_RASTER` | What runs |
|---|---|
| unset or `1` (default) | the new path |
| `0` | the original `DrawTriangle` / `DrawSprite` / `WritePixel` / `SampleTexture` (the only additions it still passes through are the `Settle` calls, which do nothing while no copy is deferred, and the CLUT generation counter) |
| `check` | the new path, plus ER-141's check mode (it turns `PS2X_GS_THREAD=check` on): the GS thread draws with the new path, the synchronous shadow backend with the original one, and the two are compared at every presented frame and readback (local memory, backend state including the texture page, returned values; `CHECK MISMATCH` lines and the `[er141]` check totals) |

Since ER-253 (patch 19, `tools/recomp/ER-253_gs_upload.md`) the same switch also selects the host-to-local upload
loop: on = ER-253's specialised loops, `0` = the original per-pixel loop, `check` = the two compared.

The choice is printed once at start: `[er143] rasteriser: on | off (original rasteriser) | check (...)`. With a raster
backend other than the CPU one, check mode has no shadow (as ER-141).

## Files

| File | Change |
|---|---|
| `ps2xRuntime/src/lib/gs/er143_gs_raster.inl` | new: mode switch, `Er143Raster`, `Er143Pixel`, `Er143SamplePoint` / `Er143Sample`, `Er143DrawTriangle` / `Er143DrawSprite`, `Er143Draw`, the decoded CLUT, `er143WritePixel`, `er143ReadTexel`, `er143Lerp4` |
| `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp` | the mode read in the constructor, the dispatch at the top of `DrawPrimitive`'s switch, CLUT generation bumps, the `Settle` calls, `SaveCaptureState`'s deferred-page case, the `#include` of the new file |
| `ps2xRuntime/include/runtime/gs/gs_cpu_backend.h` | the mode enum and setter, the new members |
| `ps2xRuntime/include/runtime/gs/gs_texture_page_cache.h` | `ResolveLazy`, `Settle`, `Lazy`, the deferred flag (`Restore` clears it) |
| `ps2xRuntime/include/runtime/gs/ps2_gs_memory.h`, `ps2xRuntime/src/lib/gs/ps2_gs_memory.cpp` | `GSMem::PageTable<psm>()`: the swizzle table each psm's `Read*` / `Write*` / `ReadTexture` case uses |
| `ps2xRuntime/src/lib/gs/gs_frontend.cpp` | `er141Start`: `PS2X_GS_RASTER=check` forces check mode and gives the shadow the original rasteriser; the start-up line |

The capture format (ER-142) and its layout fingerprint are unchanged: the new members are not part of the capture
state, and the captured texture page holds the same bytes as before.

## How to apply

`diff -ruN` output with CRLF lines like patches 14-17; after patch 17, on the CRLF checkout:
`patch -p1 --binary < er143_gs_raster.patch`. Checked by ER-143: it applies to the post-patch-17 files and gives
`game_build`'s files byte for byte, and reverse-applies on `game_build`.
