# ER-104 local change to PS2Recomp: speed-ups that change no result (description only)

This file describes, in our own words, the twelfth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-104 on Mon 23 Nov 2026. It changes four runtime files and adds one header. The diff is
`patches/er104_speed.patch` (working copy `C:\rs\recomp\patches\er104_speed.patch`). No config or generated file
changes. Kind: speed-up; every guest-visible result stays as it was (LuciDin's ruling, Mon 23 Nov 2026: default on,
the original path kept behind a switch).

Measurements, profile and options: `docs/recomp_spike.md` section 17.

## To reproduce

1. Apply patches 1 to 11 in the order of `patches/README.md`, then `er104_speed.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -u` with CRLF lines, like patches 3, 5, 6, 7 and 11). Patch SHA-1 e887a7b5...
   Checked: applies to the after-11 files giving `game_build`'s files byte for byte, and reverse-applies on
   `game_build`. The script that makes the source edits is `C:\rs\recomp\scripts\er104_speed.py`.
2. Configs and generated code as for ER-102 / ER-103 (`tools/recomp/make_configs.py`, spike doc section 6).
3. Build with `tools/recomp/build_game.bat`, which since ER-104 passes `-DPS2X_RUNTIME_OB2=ON`.

## The changes

| File, function | Change | Why it changes no result |
|---|---|---|
| `include/runtime/er104_speed.h` (new) | `PS2X_SPEEDUPS`: unset or `1` = on (default), `0` = the original code paths, `check` = on, plus the checks below | switch only |
| `vu/ps2_vu1_core.cpp`, `VU1Interpreter::commitReadyPipelines`; `ps2_vu1.h` | The interpreter keeps `m_nextCommitCycle`, the earliest ready cycle of any queued pipeline result (flags, Q, P, stores, VF / VI / ACC writes). Every queue insertion lowers it; every full commit pass recomputes it. While the VU cycle is below it, the per-cycle pass is skipped | A skipped pass would have committed nothing: an entry commits only once its ready cycle is reached, and no entry with an earlier ready cycle exists. Commits happen in the same cycles and the same order. `check` mode scans at every skip and reports any entry that would have committed |
| `vu/ps2_vu1_core.cpp`, `VU1Interpreter::startXgkick` | Resets the XGKICK state field by field instead of `m_xgkick = {}`, which also zeroed its 64 KiB packet buffer at every XGKICK (about 7,000 a second in gameplay) | `progressXgkick` writes each byte of a kick's packet before reading it (the GIFtag) or submitting it (`finishXgkick` submits `totalBytes`, reached only once `copiedBytes` covers it), so old buffer contents are never seen. `check` mode reports a submit beyond the bytes written |
| `gs/gs_cpu_backend.cpp`, `lerpChannel` (bilinear texture filtering) | `clampU8(lroundf(v))` computed inline: truncate, add 1 when the fraction is at least 0.5 | Exact: the truncation and the fraction are exact in float. Checked for all 2^32 float bit patterns, under round-to-nearest and round-toward-zero (the VU1 run sets round-toward-zero and PATH1 drawing happens inside it): 0 differences (`C:\rs\recomp\work_er104\round_test.cpp`) |
| `ps2xRuntime/CMakeLists.txt` | Option `PS2X_RUNTIME_OB2` (OFF in the CMake file, ON in our build script): `/Ob2` for the `ps2_runtime` library in RelWithDebInfo, which otherwise uses `/Ob1` | Inlining only. `/fp:precise` and every other flag stay; without `/arch:AVX2` there are no FMA instructions; the recompiled game code (`ps2EntryRunner`) keeps `/Ob1` |

## Evidence (spike doc 17)

- Busy host time per game frame, gameplay from the `p.ps2` save, standing still: 83 ms as before, 69 ms with the
  speed-ups, 78 ms with `/Ob2`, 65 ms with both (about 1.28x).
- `PS2X_SPEEDUPS=check` in gameplay with a camera turn and walking: 617,514,096 skipped commit passes checked over
  1,154,533 VU1 microprogram runs, 0 violations; no XGKICK violation.

## Not changed (seen, left for later)

- The VU1 interpreter's cycle model is still run cycle by cycle (`advanceOneCycle`, `calculatePairReadyCycle`,
  exact FMAC rounding); the texture reader's one-page cache recopies 8 KiB at every page miss; the GS backend
  mutex is shared with the presenter. Options and costs: spike doc 17.
