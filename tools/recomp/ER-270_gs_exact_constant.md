# ER-270 local change to PS2Recomp: exact constant values in triangle interpolation (description only)

This file describes, in our own words, the twenty-fourth local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-270 on Sat 28 Nov 2026. It changes two runtime files. The diff is
`patches/er270_gs_exact_constant.patch` (working copy `C:\rs\recomp\patches\er270_gs_exact_constant.patch`, SHA-1
3814bf9f...). Kind: fix on the as-shipped path, **default on** (LuciDin's ruling, Sat 28 Nov 2026, about 14:40
Eastern); `PS2X_GS_EXACT_CONSTANT=0` gives the original code. Findings and proofs: `docs/recomp_spike.md` section 33.

## The fault

Both CPU rasterisers (the original `GSCpuBackend::DrawTriangle` and ER-143's faster one in `er143_gs_raster.inl`)
interpolate a triangle's vertex colour, alpha, fog and Z per pixel as `v0 * w0 + v1 * w1 + v2 * w2` with float
barycentric weights (`w2 = 1 - w0 - w1`) and truncate the result to an integer. The weights do not sum to exactly 1
in float, so a value that is the same at all three vertices can come out just under it and be truncated one lower:
a constant vertex alpha of 128 became 127 at about half of the pixels. The GS steps each value from the first vertex
with a gradient built from vertex differences, which is exactly 0 when the three vertices agree (PCSX2's software
renderer does the same: `GSRasterizer::DrawTriangle` forms the gradients from `v1 - v0`, `v2 - v0`, `v2 - v1`; read
on GitHub, 28 Nov 2026), so every pixel gets the vertex value.

Where it shows: the beach's distant scenery (a PSMT8 panorama at TBP 8128, CLUT at 15180) is cut out by the alpha
test `TEST_1` ATE on, ATST LESS, AREF 0xFF; its background texels have alpha 0xFF, the island texels 0x80; texture
function MODULATE with vertex alpha 128 gives 255 for the background (fails, the sky shows through) and 128 for the
island. With 127 the background gives 253 and passes at the pixels where the truncation happened: a dark box with a
dot / stripe pattern over the far cliff (LuciDin's "garbled polygons at the beach").

## The change

| File | Change |
|---|---|
| `src/lib/gs/gs_cpu_backend.cpp` | `er270ExactConstantEnabled()` (reads `PS2X_GS_EXACT_CONSTANT` once; anything but `0` = on); `DrawTriangle` decides once per triangle for R, G, B, A, fog and Z whether the three vertices are equal and then uses the vertex value instead of the interpolated one |
| `src/lib/gs/er143_gs_raster.inl` | the same in ER-143's triangle loop (the file is included by `gs_cpu_backend.cpp`, so it uses the same switch) |

Values that differ between vertices are interpolated as before (their own float truncation against the GS's
fixed-point DDA is a possible later card, not touched here). Lines, points and sprites are unchanged (a line with
equal ends already gives the exact value; sprites and flat shading use one vertex).

## To reproduce

Apply patches 1 to 23 in the order of `patches/README.md`, then this one with MSYS2 GNU patch (`patch -p1 --binary`;
both files have CRLF line ends, kept in the diff), and build with `tools/recomp/build_game.bat` (and
`tools/recomp/build_gs_replay.bat` for the replay tool).
