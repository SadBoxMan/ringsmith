# ER-030 local change to PS2Recomp: depth test off when TEST.ZTE = 0 (description only)

This file describes, in our own words, the eleventh local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-030 on Sun 22 Nov 2026. It changes one runtime file. The diff is `patches/er030_zte_off.patch` (working
copy `C:\rs\recomp\patches\er030_zte_off.patch`). No config or generated file changes.

Findings and evidence: `docs/recomp_spike.md` section 16.

## To reproduce

1. Apply patches 1 to 10 in the order of `patches/README.md`, then `er030_zte_off.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -u` with CRLF lines, like patches 3, 5, 6 and 7). Base: the file
   `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp` as ER-058 left it (SHA-1 of the file 49e68b26...); patch SHA-1
   7f04cab9... Checked: applies to that file giving `game_build`'s file, and reverse-applies on `game_build`. The
   script that makes the change from the base file is `C:\rs\recomp\scripts\er030_fix.py`.
2. Configs and generated code as for ER-102 / ER-103 (`tools/recomp/make_configs.py`, spike doc section 6).
3. Build with `tools/recomp/build_game.bat`.

## The fix

| File, function | Change | Why |
|---|---|---|
| `gs/gs_cpu_backend.cpp`, `GSCpuBackend::WritePixel` | Read TEST.ZTE (bit 16). When it is 0, every pixel passes the depth test and no Z value is written; when it is 1, ZTST (bits 17-18) decides as before. A pixel that would write neither colour nor Z returns early | Upstream took the depth method from ZTST alone and ignored ZTE, so TEST = 0 was read as ZTST 0 = NEVER and the pixel was dropped. Eternal Ring's movie player sets TEST_1 = 0 in its draw env (`func_001C5F40`, A+D register 0x47), so not one movie sprite pixel was ever written: the movie pictures were invisible. The GS manual describes ZTE = 0 as depth test off; PCSX2's software renderer (the project's reference emulator) does the same: `ztst = ZTE && ZTST > ALWAYS ? ZTST : ALWAYS` and `zm = ZBUF.ZMSK \|\| ZTE == 0 ? 0xffffffff : 0` (`GSRendererSW::GetScanlineGlobalData`, PCSX2 master, read Sun 22 Nov 2026) |

Skipping the Z write matters here: the movie player does not set ZBUF, so it inherits libgraph's ZBUF (ZBP 0x8C,
PSMZ32, ZMSK 0) after the logo and title, and block address 0x8C pages is TBP 4480, the movie texture itself. A Z
write would overwrite the texture while the sprite samples it.

Whether the console writes Z with ZTE = 0 is **Unconfirmed** (the GS manual we have does not say; PCSX2's software
renderer masks it, and the movie draws correctly that way).

## Not changed (seen, left for later)

- The presenter (ER-058's line doubling of 224-line fields, **Unofficial**) shows each field on its own; the movies
  and the logos alternate two fields whose content sits half a line apart, which LuciDin sees as a subtle shake
  (spike doc 16.4; reading **Unconfirmed**).
- A freeze after Start during the opening FMV, seen once (spike doc 16.4); not traced.
