# Opcode test harness: PCSX2 vs the recomp (ER-037)

Differential test of EE opcodes (`docs/recomp_opcodes.md` 4.2 A, 4.4 items 1-4): one bare-metal kernel ELF (our own
code, no ps2sdk, no game code) runs on PCSX2 and through PS2Recomp, and every output word is compared bit for bit.
Results and the pass / fail table: `docs/recomp_opcodes.md` section 7.

| File | What |
|---|---|
| `kernels.py` | the kernel table: per kernel the instruction sequence, input / output names and the input cases (raw 32-bit patterns) |
| `gen_optest.py` | writes `optest.s`, `optest.ld` and `layout.json` (offsets, cases, hash) from `kernels.py`; `--skip=a,b` leaves kernels out (same layout) |
| `build_optest.bat` | generator + `ee-as` / `ee-ld` (2.9-ee-991111 r4, `C:\rs\toolchain`) + `check_elf.py` (segments, symbols, rabbitizer listing `optest.lst`) |
| `pcsx2_run.ps1`, `pine_dump.py` | PCSX2 runner: PCSX2.ini backup, PINE on, volume 0 (and `-Mode int`: EE + VU0 interpreters), boot the ELF, window to the secondary monitor, wait for DONE over PINE and dump the result region, kill by PID, restore the ini. **Ask LuciDin before every launch** |
| `runner_main.cpp`, `setup_runner.ps1`, `build_runner.bat`, `recomp_run.ps1` | recomp runner: recompile the ELF with the patched generator (`game_build\out\recomp`), put the C++ into the harness's own PS2Recomp tree (`C:\rs\recomp\optest\tree`, never game_build), build `ps2EntryRunner` with `runner_main.cpp` as `main` (the normal runtime path plus a watchdog that dumps the result region at DONE), run it hidden |
| `compare.py` | bitwise compare of two or more dumps; markdown table per kernel plus every differing case |
| `hw_check.py` | ER-169: compares dumps with the real-hardware answers in `kernels.HW` (ps2autotests' `.expected` files, `docs/recomp_opcodes.md` 7.6): the rank 9 `hw_*` kernels and every older case whose opcode and inputs match |

## Kernel ELF

- `.text` at 0x00100000 (`_start`, one leaf function per kernel, the thread test), `.data` after it, results at
  0x00180000: header (magic `OPT1`, state `DONE` at the end, progress, size, layout hash), then each kernel's output
  records (16-byte aligned). `_start` clears the region, runs every kernel, then the thread test, then writes DONE and
  spins.
- A kernel loops over its cases with `$8` = input record, `$9` = output record, `$16` = count; `$17` / `$22` belong to
  `_start` and the thread test. Destinations are prefilled from the input record (0x5A5A5A5A) so an unwritten
  destination shows; `sqrt.s` runs with `$f0` = 9.0 so the old operand bug gives 3.0.
- Thread test (rank 2, F3): vf0, `vmulw` by vf0w and `vdiv Q, vf0w, 4.0` in the main thread, then the same in a
  thread made with `CreateThread` / `StartThread` (syscalls 0x20 / 0x22; the child wakes the main thread with
  `WakeupThread` and calls `ExitThread`).
- ee-as 2.9 takes register numbers only (`$8`, not `$t0`) and the splat / rabbitizer spellings `Q`, `ACC`,
  `cfc2.i`.

## Run it

```
build_optest.bat                                    rem C:\rs\recomp\optest\build\optest.elf
build_optest.bat C:\rs\recomp\optest\build_int "--skip=lqc2_reg,lqc2_imm4,lqc2_imm7,lqc2_imm8,lqc2_imm13,sqc2_reg"
powershell -File setup_runner.ps1                   rem C++ into C:\rs\recomp\optest\tree
build_runner.bat
powershell -File recomp_run.ps1 -Tag r1
powershell -File pcsx2_run.ps1 -Tag p1 -Mode rec    rem LuciDin's yes first
powershell -File pcsx2_run.ps1 -Tag p2 -Mode int -Elf C:\rs\recomp\optest\build_int\optest.elf
python compare.py C:\rs\recomp\optest\build\layout.json PCSX2int=...\pcsx2_p2.bin recomp=...\recomp_r1.bin PCSX2rec=...\pcsx2_p1.bin --md out.md
python hw_check.py C:\rs\recomp\optest\build\layout.json recomp=...\recomp_r1.bin PCSX2rec=...\pcsx2_p1.bin --md hw.md
```

The harness tree is a one-time copy of game_build's sources (all local patches) without `out\`, `.git` and the
game's generated files:
`robocopy C:\rs\recomp\game_build C:\rs\recomp\optest\tree /E /XD C:\rs\recomp\game_build\out C:\rs\recomp\game_build\ps2xRuntime\src\runner C:\rs\recomp\game_build\.git`.
Re-copy it after a new local patch.

Negative control (optional): `..\er037_ab_setup.ps1 -Tree C:\rs\recomp\optest\tree` after `setup_runner.ps1`, rebuild,
then run with `PS2X_AB_SQRT_OLD=1` or `PS2X_AB_CVT_OLD=1` to see the pre-ER-036 `sqrt.s` / `cvt.w.s` fail.

## Known limits

- PCSX2 2.5.185 in interpreter mode crashes (host access violation) on `lqc2` from an unaligned address, so the
  interpreter build skips the six unaligned VU0 load / store kernels; their reference is the recompiler run.
- The VU0 status word (vi16) is recorded but differs between PCSX2's own two modes, so it is not part of pass / fail.
- Our ELF has no serial, so PCSX2 uses its global settings (recorded in each run log).
