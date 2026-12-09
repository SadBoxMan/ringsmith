# ER-259: the VU1 generator and the game's two VU1 programs (ER-139's build card 3)

Written by ER-259 (Opus 5.5, high), Fri 27 Nov 2026. Design: `docs/vu1_recomp_design.md`; runtime API (ER-258):
`tools/recomp/ER-139_vu1_recomp_rt.md`; findings and numbers: `docs/recomp_spike.md` section 31. Names (vu1gen,
segment, stub, Book, put*) are **Unofficial**.

## What it is

`tools/recomp/vu1recomp/` (Python, standard library only) turns VU1 microprograms into C++ functions whose state
equals the interpreter's at every pair boundary. It translates the two programs the game was seen to run (VU1
0x1000 and 0x2000, ER-257 Q2); 0x0000 and 0x3000 stay interpreted until a check run covers them (`--programs` adds
them). The output is **game-derived and stays outside git** (LuciDin's ruling, Thu 26 Nov 2026):
`C:\rs\recomp\game_build\ps2xRuntime\src\runner_vu1\` (`vu1gen_1000.cpp`, `vu1gen_2000.cpp`, `vu1gen.h`,
`vu1_register.cpp`, `vu1gen_report.txt`).

| File | What |
|---|---|
| `vu1recomp/__main__.py` | the command line: reads the programs from the ELF (`.vudata` copies named by `.DVP.ovlytab`), writes the files (only those whose content changed) |
| `vu1recomp/decode.py` | the interpreter's pair decode (`decodeUpperUsage` / `decodeLowerUsage` / `decodeInstructionPair`) transcribed; emits one `vu1rc::PairSummary` per pair, which `registerProgram` checks against the interpreter's own decode |
| `vu1recomp/gen.py` | the static walk of `VU1Interpreter::runLoop` and the C++ emitter |

Regeneration: `tools/recomp/build_game.bat` runs the generator before every game build (decomp venv, ELF at
`..\Decomp\disc\extract\SLUS_200.15`). By hand: `python -I tools/recomp/vu1recomp <SLUS_200.15> <out_dir>
[--programs 0x1000,0x2000] [--debug-bail]`. Regenerate whenever the generator, the runtime patches or the
interpreter change.

## How the generated code works

- **The walk** replays the interpreter's run loop at translation time, pair by pair, from each entry (`MSCAL` start,
  `MSCNT` after the E bit's delay slot) over every branch outcome, keyed by (block start, scheduler state). The state
  is the interpreter's own: every queue entry in its slot (first free slot, freed at commit), ready / issue cycles and
  write sequences relative to the block start, which lanes each pending write still owns (the latest-write rule), the
  ready cycles that can still stall a read, the EFU resource, the old-VI branch backup, whether an XGKICK may be in
  flight. One state per block, except program 0x1000's vertex loop, whose flag-queue slots rotate every second pass
  (three copies of the loop).
- **A pair** is emitted as the interpreter runs it: the commits of its stall cycles, the upper op, the lower op (both
  reading the committed registers), the queue writes in `runLoop`'s order (upper VF, lower VF, ACC, VI; values in
  slot-indexed locals), the ready cycles (`markPairWrites`), the old-VI backup, then the next cycle's commits in
  `commitReadyPipelines`' order. Arithmetic is ER-258's shared helpers (`vu1x::`), with the op fixed at translation
  time.
- **XGKICK** runs through the interpreter's own `progressXgkick` (`Ctx::xgkickCycles`), caught up before every store
  that commits while a packet may be in flight, so PATH1 reads exactly the interpreter's memory at every cycle. A
  pre-scan of the packet's GIF tags at the XGKICK boundary (`Ctx::xgkickScan`) gives its size (the finish cycle, so
  the second XGKICK's wait is computed, not looped) and finds a packet the interpreter would stop on.
- **Bookkeeping is exact** (ER-258's open decision, settled without a ruling): ready cycles, latest-write marks,
  the write sequence, ER-104's commit hint, the EFU resource, the working clip, the last upper word and the old-VI
  backup are written once per segment exit for the lanes the segment wrote (`Ctx::book()` raw pointers). Check mode
  and the replays compare every interpreter field; nothing is relaxed.
- **Bail-out** (the interpreter finishes the run from a pair boundary, the state filled slot by slot with
  `Ctx::put*`): the cycle budget would end inside the next stretch, a packet the interpreter would stop on, a store
  into a packet still in flight, a second XGKICK that must wait while results are pending, a block past 8
  specialisations. None of these happened in the 29,185 captured runs.
- **Compiler rules**: each generated file starts with `#pragma fenv_access (on)` and asserts `sizeof(long double) ==
  8`; they build as their own object library (`ps2_runner_vu1`: `/Ob2`, no unity build, no precompiled header,
  `/fp:precise` as the runtime; ER-145's LTCG / AVX2 options mirrored).

## The switch

`PS2X_VU1_RECOMP` unset or `1` = the translated programs (**default on since LuciDin's yes, Sat 28 Nov 2026, about
04:20 Eastern**, design Q8; patch 22 had unset = off), `0` = the original interpreter only, `check` = the interpreter drives the game and a shadow runs the translated code and compares
every field, the 16 KiB of data memory and the PATH1 packets. With 1 or check, a line per program at exit:
`[er259] vu1gen 0x1000: runs, ended, XGKICKs, second-XGKICK waits (cycles), bail-outs budget / packet / overlap / wait
/ cap / debug, internal` (internal must stay 0).

## Testing aids

- `--debug-bail` builds (never for play): every pair boundary may bail out; `PS2X_VU1GEN_BAIL=<seed>` picks one
  boundary per run (logged `[er259 debug] run N: bail-out at 0x...`). The replay then proves the materialised state at
  every boundary equals the interpreter's.
- `er139_vu1_replay --budget N` (patch 23): every run with an N-cycle budget, for the budget-stop path (use with
  `PS2X_VU1_RECOMP=check`; the live comparison then differs by design).

## The 23rd local patch, `er139_vu1_recomp_gen.patch`

| File | Change |
|---|---|
| `include/runtime/ps2_vu1_recomp.h`, `src/lib/vu/ps2_vu1_recomp.cpp` | the switch's default: unset = on; `Ctx::Book` / `book()`, `putVf` / `putVi` / `putAcc` / `putFlags` / `putQ` / `putP` (slot-exact queue entries), `xgkickCycles`, `xgkickScan` |
| `CMakeLists.txt` | the `ps2_runner_vu1` object library for `src/runner_vu1/*.cpp` (replaces ER-258's plain `target_sources`), `/GL` / `/arch:AVX2` with the LTCG / AVX2 options |
| `tools/er139_vu1_replay.cpp` | `--budget N` |

No interpreter file changes: with `PS2X_VU1_RECOMP=0` the game runs exactly as with patch 22.

## The fast paths (ER-260, the 25th local patch `er260_vu1_fast.patch`; spike 34)

Each program is emitted as `template <bool kFast> runT(...)`; `run` calls `runT<true>` or `runT<false>` by
`vu1rc::fastPaths()` (`PS2X_VU1_FAST`: unset or `1` = the fast paths, **default on since LuciDin's yes, Sat 28 Nov
2026 about 19:19 Eastern**; `0` = the original path). At every FMAC (forms ADD / SUB / MUL / MADD / MSUB, sources bc / Q /
I / vector), MAX / MINI and FTOI site the generator writes `if constexpr (kFast) { vu1f::... }` and then, as the `else`,
ER-259's text unchanged: deleting those two lines per site gives ER-259's files byte for byte, so `runT<false>` is the
original path. The `vu1f` helpers (`src/lib/vu/ps2_vu1_fast.h`) run the phase-1 helpers' IEEE operations on four (float)
or two (double) lanes at once, with the branches as exact masks, lanes outside dest at +0, and equal host MXCSR
exception bits; tests `ps2xTest/src/ps2_vu1_fast_tests.cpp` (`ER260_EXHAUSTIVE=1` for the 2^32-case domains). The
report line counts the sites ("fast-path sites"). Crossed forms (OPMSUB / OPMULA), ITOF, ABS, CLIP and the lower ops keep
the phase-1 code in both instantiations.

## The tight path (ER-378, the 44th local patch `er378_vu1_tight.patch`; spike 58)

Each program also gets a third path, the function `runTight`; `run` calls it when `vu1rc::tightPath()` says so (`PS2X_VU1_TIGHT`:
unset or `1` = on, `0` = `runT` by `PS2X_VU1_FAST`; `PS2X_VU1_FAST=0` always means `runT<false>`). It is `runT<true>`'s
text with the differences below; `runT`'s own text is unchanged. In `gen.py` a line that differs is an `Alt` (its tight text,
or none), and `TIGHT_HELPERS` names the helpers taken from `src/lib/vu/ps2_vu1_tight.h`.

- `VU1T_FLATTEN` (`[[msvc::flatten]]`) inlines every helper; only the runtime's calls are left.
- `vu1t::fmac` / `ftoi`: double constants as bit patterns; `fmac` builds MAC, status and sticky bits in one vector.
  `vu1t::divValue` / `eleng`: no library call.
- VF / ACC commits, full LQ and full SQ copy 16 bytes at a time.

Compared with the phase-1 helpers in `ps2xTest/src/ps2_vu1_fast_tests.cpp`, host exception bits included.

## The homes path (ER-379, the 47th local patch `er379_vu1_homes.patch`; spike 62)

Each program also gets a fourth path, `runHomes`; on the tight path `run` calls it when `vu1rc::homesPath()` says so
(`PS2X_VU1_HOMES`: unset or `1` = on, `0` = `runTight`). `runT` and `runTight` are emitted byte for byte as before.
`runHomes` comes from a second walk of the program (`Gen(sink=True)`) and has the tight path's operations with three
differences:

- **Value homes.** Every `s.vf` / `s.vi` / `s.acc` / `s.q` / `s.p` / `s.i` / `s.r` / `s.mac` / `s.clip` / `s.status` of
  the body is a local (`hvf`, `hvi`, ...), loaded after `VU1State &s` and written back at every exit that hands the
  state to other code (each bail-out stub, the run end before `c.flush()`; a `TightOnly` marker line in `gen.py`).
  Nothing the generated code calls during a run reads those registers.
- **Bookkeeping carried to the exits.** A block does not write its ready cycles, latest-write marks, branch backup and
  last upper word at its end: the walk carries them in its state (`St.bk`, part of the specialisation key) to the next
  block, whose exits write them unless it rewrites them first; at a block end only what the block before carried and
  this block did not rewrite is written. A loop body rewrites the same entries every pass, so the loop head reaches
  the same carried set each time (no extra specialisation in either program) and the loop writes nothing at its back
  edge. Where the base cycle moves by a run-time amount (the second XGKICK's wait) everything carried is written.
- **MAC liveness.** A MAC commit is kept only if it is the last before an exit or a flag read; an FMAC computes its
  MAC (`vu1t::fmac<..., kMac>`) only if its flag entry is pending at an exit or its commit is kept.

The report gives `runTight's walk (ER-379): ...` per program (specialisations, stubs, homes, bookkeeping entries carried
and written on an edge, MAC commits kept and FMACs computing MAC) and that walk's blocks.
