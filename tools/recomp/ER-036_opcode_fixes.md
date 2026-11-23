# ER-036 change: three EE opcode fixes (description only)

This file describes, in our own words, the local PS2Recomp patch (GPL-3.0, base commit `e5636981`)
`patches/er036_opcode_fixes.patch` (working copy `C:\rs\recomp\patches\`), made by ER-036 on Mon 23 Nov 2026. It
fixes findings F1, F2 and F4 of `docs/recomp_opcodes.md` (ER-020); F3 (vf0) was already fixed by ER-103's patch.
All three make the recompiled code do what the EE does, so they are as-shipped fixes and always on (no switch).
Runs and numbers: `docs/recomp_spike.md` section 18.

## 1. `sqrt.s` reads ft (F1)

| File | Change |
|---|---|
| `ps2xRecomp/src/lib/fpu_translator.cpp` | `COP1_S_SQRT` emits `FPU_SQRT_S(ctx->f[ft])` instead of `ctx->f[fs]` |

The R5900 encodes `sqrt.s fd, ft` with the operand in the ft field (bits 16-20) and fs = 0, like `rsqrt.s`, whose
translation already read ft. The translator read fs, so every one of the game's 59 `sqrt.s` sites (44 functions,
all game code) took the root of `$f0`. After the fix the generated code reads `$f12` at 52 sites, `$f20` at 6 and
`$f2` at 1 (for example `0x0010738C`, word `0x460C0184` = `sqrt.s $f6, $f12`). The runtime helper `ps2_fsqrt`
(root of |ft|, 0 for an exponent-0 operand) is unchanged; it already matched PCSX2's interpreter (`SQRT_S` in
`pcsx2/FPU.cpp`, which also reads Ft).

## 2. `cvt.w.s` truncates and saturates (F2)

| File | Change |
|---|---|
| `ps2xRuntime/include/ps2_runtime_macros.h` | `FPU_CVT_W_S` calls the new `ps2_fcvt_w` instead of `(int32_t)nearbyintf(x)` |

The EE converts toward zero; the old macro rounded to nearest (so `(int)f` in the game's C came out one too high
for about half of all fractional values) and left out-of-range values to the host (MSVC gives 0x80000000 for both
signs). `ps2_fcvt_w`: if the exponent field is at most 157 (|x| < 2^31) the result is the host truncation (an
exponent-0 pattern gives 0, as the PS2 reads it as zero); otherwise, exponent 255 included, 0x7FFFFFFF for a
positive and 0x80000000 for a negative sign. This is the rule of PCSX2's EE FPU interpreter (`CVT_W` in
`pcsx2/FPU.cpp`, master at commit 6d05c7e, read through the GitHub API with LuciDin's yes on Mon 23 Nov 2026); it
was not checked against hardware. The generated code does not change (it calls the macro); the 423 sites (412 in
game code) change through the header.

Checked on the host (`C:\rs\recomp\work_er036\unit\cvt_test.cpp`, built with the same `/fp:precise`): for all
2^32 bit patterns `ps2_fcvt_w` equals an independent reference (the pattern's PS2 value, exponent 0 = zero and
exponent 255 = an ordinary exponent, truncated, then clamped to the int32 range): 0 mismatches. 201,326,592 of the
patterns below 2^31 in magnitude give a different result than the old macro.

## 3. 128-bit loads and stores drop the low 4 address bits (F4)

| File | Change |
|---|---|
| `ps2xRecomp/src/lib/instruction_translator.cpp` | `lq`, `sq`, `lqc2`, `sqc2` pass their address through `PS2_ADDR128(...)`; a constant (resolved) address keeps its fast path when it is aligned and takes the run-time path otherwise |
| `ps2xRuntime/include/ps2_runtime_macros.h` | `PS2_ADDR128` / `ps2Addr128`: returns `addr & ~15`; an unaligned address also calls a cold counter, `ps2NoteUnaligned128` |

The EE accesses the aligned quadword and ignores bits 0-3 of the address. The recompiled fast path read or wrote 16
bytes at the unaligned address, and the slow path (`PS2Memory::read128` / `write128`) threw. Both now get the
masked address, so the trace and MMIO paths see it too. The VU0 `vlqi` / `vsqi` paths (F10) are not touched.

The counter (permanent, no cost unless an address is unaligned): unaligned addresses are counted per guest PC
(`ctx->pc`, which the generated code sets before each instruction) in a 1,024-slot table. With
`PS2X_LOG_UNALIGNED128=1` the 1st, 2nd, 4th, 8th, ... hit of each PC goes to stderr as
`[unaligned128] pc=... addr=... hit=N (pc), total=T`; without it nothing is printed.

Generated code: 878 sites now read `PS2_ADDR128(`, and the 11 constant-address sites are all aligned (unchanged).
Against ER-102's output, 162 of the 3,612 files change, and every difference is one of the two translator changes
(checked by undoing both textually: `C:\rs\recomp\work_er036\normalize_check.py`, 0 unexplained). Recompiler:
3,609 functions, 3,370 recompiled, 239 stubs, 0 decode failures, 0 unhandled instructions.

## To reproduce on a fresh clone of e5636981

1. Apply the earlier patches in order (`patches/README.md`), then `git apply --ignore-whitespace
   er036_opcode_fixes.patch` (the three files are untouched by the earlier patches; checked by ER-036: it applies
   to e5636981's files and gives `game_build`'s three files byte for byte, and it reverse-applies on `game_build`).
2. Rebuild `ps2_recomp` (the translator changed). ER-036 built it from `game_build`'s sources into
   `game_build\out\recomp` (`C:\rs\recomp\work_er036\build_recomp_er036.bat`, dependencies from
   `PS2Recomp\out\rel\_deps`), so the clean `PS2Recomp` tree stays at e5636981.
3. `ps2_recomp` on the config (`C:\rs\recomp\work_er036\cfg_split.toml` = ER-102's with the output folder changed),
   copy the changed files into `game_build`, build with `tools/recomp/build_game.bat`.
