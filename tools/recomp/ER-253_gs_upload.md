# ER-253 local change to PS2Recomp: faster host-to-local uploads, the same writes (description only)

This file describes, in our own words, the nineteenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-253 on Thu 26 Nov 2026. It changes one runtime file, `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp`. The diff
is `patches/er253_gs_upload.patch` (working copy `C:\rs\recomp\patches\er253_gs_upload.patch`), made on top of
patch 18. Kind: speed-up, as-shipped path (every guest-visible result unchanged, proven); default on, with ER-143's
switch: `PS2X_GS_RASTER=0` runs the original upload loop, `PS2X_GS_RASTER=check` compares the two live.

Findings, proofs and numbers: `docs/recomp_spike.md` section 26.

## What it does

`GSCpuBackend::UploadImage` (the image data of a host-to-local transfer: textures, CLUTs, the movie pictures) wrote one
pixel at a time: a `switch` on the destination psm, then `WriteVramUnlocked` (a `Settle` of ER-143's deferred texture
page copy and a call through the psm function table to `WriteCT32` / `WriteP8` ...), then `advancePixel` (a `min`, a
division and a remainder by the transfer width). The new path keeps the same writes in the same order and drops the
repeated work:

- **One loop per destination psm** (`er253UploadWide<psm, bytes>` for CT32 / Z32, CT24 / Z24, CT16 / CT16S / Z16 /
  Z16S and T8 / T8H; `er253UploadT4<psm>` for T4 / T4HL / T4HH), chosen once per upload.
- **Same address and store.** Each pixel's address is `PixelStorageTraits<psm>::Address`'s expression with the same
  swizzle table the psm's `Write*` function passes (`GSMem::PageTable<psm>()`, ER-143); the store is the body of
  `PixelStorageTraits<psm>::Write` after its address (`er253Store`). For the one-value-per-pixel formats the pixels go
  in runs that stay inside one row of the transfer and one page column; `PageId` depends on x only through
  x / page width, so the page number and the table row are taken once per run. T4 formats call
  `PixelStorageTraits<psm>::Write` itself per pixel (two pixels per byte, the second only if the transfer has room,
  as the original).
- **Same coordinates.** The column and row of `copiedPixels` are stepped instead of divided
  (copiedPixels = row x width + column), so x = DSAX + column and y = DSAY + row as `advancePixel` computes them.
- **Same transfer state.** `copiedPixels`, `x`, `y`, `totalPixels` and `direction` end as the per-pixel loop leaves
  them, including x / y staying on the last pixel when the transfer completes, and an upload that ends with fewer
  bytes than one pixel dropping them (the original returns there).
- **One `Settle` per upload**, just before the first write (none if the upload writes nothing, as the original); the
  original's per-write `Settle` does nothing after the first, since nothing in an upload defers a new page copy.
- **Fallback.** The original loop runs when `PS2X_GS_RASTER=0`, in check mode's shadow backend, and for a transfer
  state whose x / y are not at `copiedPixels`' position (never from `BeginTransfer` / `advancePixel`; only a
  hand-made capture state could do that). Other psm values write nothing in either path.

## Switches

| `PS2X_GS_RASTER` | Upload path |
|---|---|
| unset or `1` (default) | the ER-253 loops (and ER-143's rasteriser) |
| `0` | the original per-pixel loop (and the original rasteriser) |
| `check` | the ER-253 loops on the GS thread, the original loop in ER-141's synchronous shadow backend, compared at every presented frame and readback (local memory, backend state incl. the transfer state, returned values) |

No separate switch: the upload loops ride on ER-143's, so the original path and the check mode come with it. The
start-up line is ER-143's (`[er143] rasteriser: ...`), unchanged.

## Files

| File | Change |
|---|---|
| `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp` | `er253Store`, `er253UploadWide`, `er253UploadT4` (anonymous namespace before `UploadImage`), the dispatch at the top of `UploadImage`'s loop |

The capture format (ER-142) is unchanged.

## How to apply

`diff -ruN` output with CRLF lines like patches 14-18; after patch 18, on the CRLF checkout:
`patch -p1 --binary < er253_gs_upload.patch`. Checked by ER-253: it applies to the post-patch-18 file and gives
`game_build`'s file byte for byte, and reverse-applies on `game_build`.
