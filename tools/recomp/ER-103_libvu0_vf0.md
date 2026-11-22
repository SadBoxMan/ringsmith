# ER-103 change: libvu0 bindings and vf0 (description only)

This file describes, in our own words, the change ER-103 (with ER-102) made on Sun 22 Nov 2026. Two parts: our
pipeline script `tools/recomp/make_configs.py` (in git) no longer binds eleven libvu0 functions to PS2Recomp's HLE
handlers, so the shipped code is recompiled; and one local PS2Recomp patch (GPL-3.0, base commit `e5636981`),
`patches/er103_libvu0_vf0.patch` (working copy `C:\rs\recomp\patches\`), pins vf0 in every CPU context and rewrites
the three clip handlers to the shipped logic.

Findings, the full binding list and the runs: `docs/recomp_spike.md` section 15.

## 1. libvu0 bindings (`make_configs.py`, `DROP_STUBS`)

PS2Recomp's analyzer recognises the SDK's libvu0 (0x001D7310-0x001D7FF0 in `SLUS_200.15`) and binds 28 functions to
HLE handlers in `ps2xRuntime/src/lib/Kernel/Stubs/VU.cpp`. ER-103 read each shipped function (the decomp's
`asm/nonmatchings/sdk/libvu0/`) and compared it with its handler: 14 match (up to rounding and divide-by-zero
edges), 14 do not. Eleven of the fourteen are now recompiled from the shipped code (as shipped first); `sceVu0Normalize`
was already (ER-074).

| Function (analyzer name, Unconfirmed) | Difference |
|---|---|
| `sceVu0MulMatrix` 0x001D7340 | shipped: each row of the third argument times the second (out = a2 . a1 in row-vector form); HLE: a1 . a2 |
| `sceVu0InnerProduct` 0x001D73A8 | shipped: xyz dot product; HLE adds w * w |
| `sceVu0CameraMatrix` 0x001D7940 | shipped normalises xyz and writes w = 0 (through 0x001D73D0); HLE uses the 4-component length |
| `sceVu0NormalLightMatrix` 0x001D79F0 | the same, and the HLE leaves -w terms in row 3 after the transpose |
| `sceVu0RotTransPers` 0x001D7E08, `sceVu0RotTransPersN` 0x001D7DB0 | shipped: flag 0 = `vftoi4` on all four lanes, flag != 0 = `vftoi0` on z and w; the HLE has the flag reversed |
| `_sceVu0ecossin` 0x001D7658 | a register helper (angle in vf6.x, sign flag in $a3; returns vf4 = (sin, cos, 0, 0) and vf5 = 0); the HLE reads `$f12` and writes `*$a0` |
| `sceVu0RotMatrixZ / X / Y` 0x001D76D0 / 0x001D7778 / 0x001D7820, `sceVu0RotMatrix` 0x001D78C8 | same matrices, but the shipped sine and cosine come from the helper above (a 9th-order sine series on pi/2 -+ angle and sqrt(1 - sin^2), valid for angles in [-pi, pi]); the HLE uses `std::cos` / `std::sin` |

The generated code for the eleven was checked: the mid-function entries of the RotMatrix family (`j 0x001D7700` and
its siblings) become local jumps, and the helper's `vsqrt` with the stray `fsf` field translates as in ER-074.

## 2. Local patch `er103_libvu0_vf0.patch`

| File | Change | Why |
|---|---|---|
| `ps2xRuntime/include/ps2_runtime.h` | the `R5900Context` constructor sets vf0 = (0, 0, 0, 1) | vf0 is a constant on the VU. The constructor zeroed it, and `EeScheduler::startThread` builds each new thread's context with `R5900Context{}`, so VU0 macro code on any thread other than the main one read vf0.w = 0 (finding F3 of `docs/recomp_opcodes.md`; planned for ER-036). Eternal Ring starts six threads at boot (entries 0x001C5798 and 0x001C8B48, three each) |
| `ps2xRuntime/src/lib/Kernel/Stubs/VU.cpp` | `sceVu0ClipScreen`, `sceVu0ClipScreen3`, `sceVu0ClipAll` follow the shipped code | The shipped functions clear the VU0 status flag (`ctc2 $0, vi16`), run a few `vsub`, and return the sticky zero / sign bits (`cfc2 vi16`, `andi 0xC0`): ClipScreen is 0 only when 0 < x < 4096, 0 < y < 4096 and w > 0; ClipAll returns 0 as soon as one vertex has every lane of t - lo * t.w, t.w - lo.w, hi * t.w - t and hi.w - t.w above zero, else 1. The HLE tested |x|, |y| against 4096 around zero (ClipAll: x and y only, inclusive) and returned other codes. They cannot simply be recompiled: PS2Recomp's macro-mode `vsub` never sets the status flags, so the recompiled code would always say "on screen" |

None of the three clip functions, nor InnerProduct, CameraMatrix, NormalLightMatrix, RotTransPers / N or RotMatrix,
is called by the game directly (by our call-site count); the fixes keep every binding as shipped should code reach
them.

## To reproduce on a fresh clone of e5636981

1. Apply the earlier patches in order (`patches/README.md`), then `git apply --ignore-whitespace
   er103_libvu0_vf0.patch` (checked by ER-103: applies forward to the e5636981 files, giving `game_build`'s two
   files, and reverse-applies on `game_build`).
2. `make_configs.py` with the analyzer TOML, a work folder and the split CSV (spike doc section 6), then `ps2_recomp`
   on `cfg_split.toml`. Against ER-074's output: 11 function files change (the eleven above, now recompiled), plus
   `register_functions.cpp` and `ps2_recompiled_stubs.h`. Recompiler: 3,609 functions, 3,370 recompiled, 239 stubs,
   0 decode failures, 0 unhandled instructions.
3. Copy the changed files into `game_build` and build with `tools/recomp/build_game.bat`.
