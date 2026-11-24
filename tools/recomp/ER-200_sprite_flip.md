# ER-200 local change to PS2Recomp: mirrored sprites (description only)

This file describes, in our own words, the sixteenth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-200 on Tue 24 Nov 2026. It changes one runtime file. The diff is `patches/er200_sprite_flip.patch`
(working copy `C:\rs\recomp\patches\er200_sprite_flip.patch`). Kind: fix (as-shipped path, default on;
`PS2X_SPRITE_FLIP=0` runs the original code for A/B).

Findings, the proof and LuciDin's check: `docs/recomp_spike.md` section 22.

## To reproduce

1. Apply patches 1 to 15 in the order of `patches/README.md`, then `er200_sprite_flip.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -u` with CRLF lines, like patches 11, 12, 14 and 15). Base: the file
   `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp` after patch 15 (ER-142 is the last patch that changed it); patch SHA-1
   a218291f.... Checked: applies to that file giving `game_build`'s file byte for byte, and reverse-applies on
   `game_build`. The edit script is `C:\rs\recomp\work_er200\scripts\er200_edits.py` (mode `spriteflip`).
2. Build with `tools/recomp/build_game.bat` (and `tools/recomp/build_gs_replay.bat` for the replay tool).

## The fix

| File, function | Change | Why |
|---|---|---|
| `gs/gs_cpu_backend.cpp`, `GSCpuBackend::DrawSprite` | When the two sprite vertices come right to left (x0 > x1) or bottom to top (y0 > y1), the texture coordinates are swapped together with the corners, so the texture runs from vertex 0's coordinate at vertex 0's corner to vertex 1's at vertex 1's | Upstream sorted the screen corners (`std::swap(x0, x1)`, `std::swap(y0, y1)`) but kept u0 / v0 at the new left / top edge, so a sprite the game gives in reverse order to mirror it came out unmirrored. On the GS each vertex of a sprite carries its own texture coordinate and the texture is interpolated between them, so reversed corners draw the texture mirrored. Eternal Ring's menu boxes draw their corner and edge pieces that way: in the port every box corner showed the same (top-left) piece and the right-hand borders sat inside the boxes (LuciDin, Tue 24 Nov 2026: "the same top right corner repeated with no translation or rotation") |

A switch, read once: `PS2X_SPRITE_FLIP=0` keeps the original behaviour (for A/B only).

## Not verified / Unconfirmed

- The GS rule (each sprite vertex keeps its texture coordinate, so reversed corners mirror the texture) is read from
  how the GS defines a sprite (two vertices with their own attributes); no hardware test and no PCSX2 source was
  read for this card. The result matches what LuciDin expects from PCSX2 / the PS2 (corners mirrored, borders on
  the box edges).
- Only sprites (PRIM 6) are changed; triangles and strips interpolate per vertex already.
- Only the pause menu (Waterfall Cavern save, `p.ps2`) was proven by replay; the save / Load screen and title boxes
  were checked by eye (run 13).
