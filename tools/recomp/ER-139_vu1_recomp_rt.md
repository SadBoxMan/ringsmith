# ER-258 local change to PS2Recomp: VU1 recompiler runtime and shared exact helpers (description only)

This file describes, in our own words, the twenty-second local change to PS2Recomp (ran-j, GPL-3.0, commit
`e5636981`), made by ER-258 (ER-139's build card 2, the design's "ER-139b") on Fri 27 Nov 2026. The diff is
`patches/er139_vu1_recomp_rt.patch` (working copy `C:\rs\recomp\patches\er139_vu1_recomp_rt.patch`), applied after
patch 21. Kind: speed-up groundwork on the as-shipped path. With `PS2X_VU1_RECOMP` unset (the default) the game runs
the interpreter as before: the only extra work per VU1 run is the test of one plain `bool`.

Findings and numbers: `docs/recomp_spike.md` section 30. Design: `docs/vu1_recomp_design.md` (sections 3, 5 and 8).

## What it is for

ER-259 will generate one C++ function per VU1 microprogram. This patch is everything those functions need from the
runtime, proven before any of them exists:

- **The interpreter's exact arithmetic as shared helpers** (`src/lib/vu/ps2_vu1_exact.h`, namespace `vu1x`,
  Unofficial name): FMAC values and exact results, lane / MAC / status flags, product-sum sticky bits, the commit
  merges, CLIP, MAX / MINI / ABS / ITOF / FTOI, FDIV and EFU values, integer ALU, LSU addresses, branch targets, R,
  GIF tag sizes. **The interpreter itself calls them** (LuciDin's ruling on design Q6, Fri 27 Nov 2026, about
  14:40 Eastern: one implementation, so generated code and interpreter cannot drift).
- **The runtime side** (`include/runtime/ps2_vu1_recomp.h`, `src/lib/vu/ps2_vu1_recomp.cpp`, namespace `vu1rc`,
  Unofficial): a program registry keyed by micro-memory window bytes and entry pcs, the dispatch inside
  `VU1Interpreter::run`, the bail-out materialisation API (a translated program hands the rest of a run to the
  interpreter at any pair boundary), the registration decode check, and the switch with its check mode.

## The switch

| Variable | Values |
|---|---|
| `PS2X_VU1_RECOMP` | (ER-259, patch 23: unset now means `1`, LuciDin's yes for default on, Sat 28 Nov 2026.) unset or `0`: the original interpreter only (the dispatcher is never asked; the default until LuciDin's yes, design Q8). `1`: translated programs where registered, the interpreter for everything else (each missed pc logged once with its reason). `check`: the interpreter drives the guest; a shadow interpreter object replays every VU1 run from the same entry state with translated programs on, its PATH1 packets captured and never submitted, and the two are compared field by field (every interpreter field ER-257's capture records), plus the 16 KiB of VU1 data and the packets; a summary line at exit |
| `PS2X_VU1_RECOMP_PROGRAMS` | bit mask of the program windows used (bit k = VU address 0x1000 * k); default all |
| `PS2X_VU1_RECOMP_DUMP` | a folder: at the first miss of each code generation the 16 KiB micro memory is written there (game data, outside git), an optional generator input |

A run uses a translated program only if: the code buffer is the VU1 micro memory, the registered window's bytes
equal the live micro memory (compared again only when `PS2Memory`'s VU1 code generation moved), the start pc is a
registered entry, the window is enabled by the mask, and the scheduler state is canonical (no stop request, nothing
pending in any queue, no XGKICK, branch or halt in flight, no old-VI backup, the working clip equal to clip, every
ready cycle at or below the cycle).

Check mode sorts a difference into one of two counters: a **mismatch** (any register, flag, queue entry, the cycle,
the XGKICK state, data memory or packets) or **bookkeeping only** (write sequences, latest-write marks, ready cycles,
ER-104's next-commit hint, the last upper word, a stale branch backup: fields that never change a later result once
their entries are committed). ER-259 decides whether its code keeps the bookkeeping exact too (the hand-translated
test program below does).

## For the generated code (ER-259)

A translated program is `vu1rc::Exit fn(vu1rc::Ctx &ctx, uint32_t entryPc)`, registered with
`vu1rc::registerProgram(desc)` from a static initialiser. `desc` carries the window (VU address, size, the exact
bytes), the entry pcs and one `PairSummary` per pair (the decode its schedule assumed); registration compares every
summary with the interpreter's own `decodeInstructionPair` and refuses the program on any difference. Inside `fn`:

- `ctx.st` (the interpreter's `VU1State`), `ctx.data` / `ctx.dataSize`, `ctx.cycle()` / `setCycle()`,
  `ctx.budgetEnd`;
- the arithmetic through `vu1x::` (for example `vu1x::fmac<FmacForm::Madd, FmacSrc::Bc>(dest, bc, vs, vt, acc, q, i,
  lanes)`, `fmacMacStatus`, `statusAfterFmac`, `clipFlags`, `divValue`, ...), under round-toward-zero (`run` sets it);
- **bail-out**: fill the queues with what is still pending (`pendVf` / `pendVi` / `pendAcc` with their ready
  cycles, `pendFlags`, `pendQ`, `pendP`, `pendStore`, `setEfuResourceReady`), the bookkeeping of writes already
  committed (`noteVfWrite` / `noteViWrite` / `noteAccWrite`), `setWorkingClip`, `setBranchBackup`, `setCurrentUpper`;
  set `st->pc` to the next pair and return `Exit::Bailout`: `run` continues in its own loop (`runLoop`);
- **end**: materialise the same way, `ctx.flush()` (the interpreter's `flushPipelines`), clear `ebit` /
  `haltAfterDelaySlot`, set the pc after the delay slot, return `Exit::Ended`;
- `Exit::NotHandled` only when nothing was changed;
- XGKICK through the interpreter's own pipeline: `xgkickStart`, `xgkickCycle` (one PATH1 cycle), `xgkickActive`.

The generated sources go in `ps2xRuntime/src/runner_vu1/*.cpp` (outside git); the CMake glob compiles them into the
game and into `er139_vu1_replay`. Without files there nothing is registered.

## To reproduce

1. Apply patches 1 to 21 in the order of `patches/README.md`, then `er139_vu1_recomp_rt.patch` with MSYS2 GNU patch
   (`patch -p1 --binary`; a `diff -ruN` of CRLF files, like patch 21).
2. Build the game with `tools/recomp/build_game.bat` (`ps2_vu1.h` is included by `ps2_runtime.h`, so every
   generated file recompiles once), the VU1 tests with `tools/recomp/build_vu1_tests.bat` (CMake target
   `er139_vu1_tests`, not built by default: the game's own runtime flags), the replay with
   `tools/recomp/build_vu1_replay.bat`.
3. `er139_vu1_tests.exe` runs upstream's VU1 tests, the differential tests, the runtime tests and the benchmark's
   equality check; `ER258_TEST_SCALE=<n>` multiplies the differential case counts, `ER258_BENCH=<n>` times the
   benchmark.

## The changes

| File | Change |
|---|---|
| `src/lib/vu/ps2_vu1_exact.h` (new) | The shared exact helpers (`vu1x`) |
| `src/lib/vu/ps2_vu1_core.cpp` | `normalizeOperand` / `normalizeResult` call the helpers; the FMAC chain (`applyFmacDest`, `normalizeFmacResult`, `calculateFmacExactResult`, `normalizeFmacExactResult`, `calculateFmacProductSticky`) becomes `execFmac` over `vu1x::fmac`; flag words, commit merges, clip shift, Q / P queue normalisation, VI commit and GIF tag sizes call the helpers; `run`'s loop moves unchanged into `runLoop`; the dispatch call and check-mode hooks in `run`; a packet tap / sink in `finishXgkick` (check mode, tests) |
| `src/lib/vu/ps2_vu1_upper.cpp` | Every FMAC op goes through `execFmac`; the other ops call the helpers; only the operands an op reads are normalised (the original normalised all twelve lanes plus Q and I for every op; the unread ones never mattered) |
| `src/lib/vu/ps2_vu1_lower.cpp` | Addresses, integer ALU, flag reads, branch targets, MTIR / MFIR, FDIV, EFU and R call the helpers |
| `include/runtime/ps2_vu1.h` | `friend struct vu1rc::Access;`, `execFmac` and `runLoop` declared, the six FMAC member declarations removed (no data member added or changed: ER-257's capture format and `er139::kVersion` stay) |
| `include/runtime/ps2_vu1_recomp.h`, `src/lib/vu/ps2_vu1_recomp.cpp`, `src/lib/vu/ps2_vu1_recomp_detail.h` (new) | The runtime side (`vu1rc`) |
| `tools/er139_vu1_replay.cpp` | Prints `PS2X_VU1_RECOMP` and the recompiler counters; exit 1 on a check-mode difference |
| `tools/er139_vu1_tests_main.cpp` (new), `CMakeLists.txt` | Target `er139_vu1_tests`; `ps2_vu1_recomp.cpp` in `ps2_runtime`; the `src/runner_vu1/` glob |
| `ps2xTest/src/ps2_vu1_exact_tests.cpp`, `ps2_vu1_recomp_tests.cpp`, `ps2_vu1_bench.cpp` (new), `ps2xTest/CMakeLists.txt`, `ps2xTest/src/main.cpp` | The tests (also registered in upstream's `ps2x_tests`, which was not built here) |
