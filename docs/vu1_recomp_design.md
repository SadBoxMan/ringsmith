# VU1 static recompilation: design (ER-139)

Written by ER-139 (Opus 5.5, xhigh), Thu 26 Nov 2026, from 13:30 Eastern. **Design only: nothing is built, no
runtime file changed, no game or PCSX2 run.** The build cards that follow are listed in section 8. Every reading of
the game's microcode in this document comes from two scratch scripts run on the original ELF (section 10). Their
listings are game data and stay in `C:\rs\recomp\work_er139\out\`. Code citations are to `C:\rs\recomp\game_build`
(PS2Recomp e563698 plus the 20 local patches). Labels for parts of the microprograms ("init", "batch entry",
"vertex loop", "epilogue") are **Unofficial**.

## 0. Short answer

- **What runs.** VU1 runs four small microprograms (146-220 instruction pairs each). Each one has the same shape:
  an init part, a batch entry that reads VIF1 TOP, one vertex loop (one backward `IBNE`) and an epilogue with two
  `XGKICK`s. One E bit ends each program, and a `B` back to the batch entry follows it, so `MSCNT` runs the next
  batch without the init part. None of the four has an indirect jump, a branch in a delay slot, a D or T bit or a
  reserved encoding.
- **The timing can be worked out ahead of time.** A static walk with the interpreter's own rules (section 4)
  finds exactly **one pipeline state at every block start** in all four programs. The loop is a fixed point from
  its first iteration on. So every stall, every commit of a pending flag, Q, P or register write, and every
  stale-or-fresh read is known at translation time. Only two things depend on data at run time: the length of
  each `XGKICK` packet (when the transfer finishes, whether the second `XGKICK` waits, which late stores the
  packet still sees) and the loop's trip count. When the second `XGKICK` would wait, nothing else is pending, so a
  wait only moves the cycle counter.
- **Design.** A Python generator (Recomp `tools/recomp/vu1recomp/`) turns each program into one C++ function.
  Inside it, blocks are labels, each pair is straight-line code, and pending results are locals that are committed
  at the exact cycle the interpreter commits them. So at every pair boundary the VU1 state (registers, flags, Q,
  P, I, R, data memory, cycle counter, `XGKICK` state) equals the interpreter's.
  - The arithmetic calls exact helpers transcribed from the interpreter (section 3) and specialised at translation
    time.
  - The `XGKICK` copy is done lazily, with the interpreter's exact cycle rule.
  - Anything unusual bails out: the generated code fills the interpreter's queues with the pending state and lets
    the interpreter finish the run. That covers an unknown program or entry point, a pipeline not empty at
    `MSCNT`, the 65,536-cycle budget, and a malformed `XGKICK` packet.
  - `PS2X_VU1_RECOMP` switches it: `1` = on, unset or `0` = the original interpreter (ER-258: unset stays off until
    LuciDin's yes, Q8), `check` = the interpreter
    drives the guest while the generated code runs on a shadow copy and is compared after every run. The generated
    C++ stays outside git (LuciDin, Thu 26 Nov 2026, about 14:00 Eastern: "Outside git").
- **Proof.**
  - A VU1 run capture with an offline replay tool (the ER-142 pattern for VU1), which also settles ER-145's
    question about LTCG on the VU1 side.
  - A differential test of every helper against the interpreter.
  - The live check mode over a named set of runs.
  - Byte-identical `PATH1` packets in the same order, which make the GS input, and so the frames, identical.
- **Built (ER-259, spike 31).** The generator translates the two programs the game runs; every replay and live compare gives 0 differences, live VU1 is 3.3-3.5x faster (save room 27 -> 56-60 FPS, corridor 12 -> 30, beach 8-10 -> 20), and it is on by default (LuciDin, Q8).
- **The next step (ER-365, Sun 6 Dec 2026): section 11.** Where the generated code's 7-11.5 ms per frame at the
  Hardware dips goes, what more can be settled at translation time with every result and all the bookkeeping exact,
  three build cards with estimates and proofs. Design only.
- **Speed (estimate written before the build).** The profile shows that about 42% of the interpreter's time is its exact arithmetic,
  which the generated code must still do. About 52% is the cycle model, which goes away. Expected gain: about
  **4-6x** for VU1 with the helpers as transcribed, and about **8-10x** with proven faster flag paths (an optional
  later card). Corridor game thread: about 87 ms now, about 21-26 ms after phase 1 and about 16-18 ms after phase
  2. The GS thread (18.9 ms there) then becomes the limit, so 60 FPS in the corridor and on the beach also needs
  the GS work (ER-144, ER-252). The save room should reach 60 FPS.

## 1. The four programs

The game uploads its VU1 code with VIF `MPG` from DMA packets in `.vudata`; `.DVP.ovlytab` names them (load
address, VU address). The four `.DVP.overlay..*` sections in the file hold filler bytes (0x72 or 0x00), not the
code. This corrects Decomp `docs/toolchain.md` 2.3, which reads them as copies "for the debugger (Unconfirmed)";
that edit is listed as a follow-up. Each load copy starts right after a VIFcode `MPG` (0x4A) whose NUM and IMM
agree with the table.

| VU1 address | Pairs | Load copy (`.vudata`) | SHA-256 of the code | Block starts | E bits | I bits | XGKICK | Lower FDIV / EFU | Flag reads |
|---|---|---|---|---|---|---|---|---|---|
| 0x0000 | 148 | 0x00353420 | `1047e850...663d` | 5 | 1 (0x0480) | 4 | 2 | DIV 4 | FCAND 5 (clip only) |
| 0x1000 | 167 | 0x00352EB0 | `421c703c...1df2` | 5 | 1 (0x1518) | 6 | 2 | DIV 4 | FCAND 5 |
| 0x2000 | 220 | 0x003527A0 | `8b3e705f...5d57` | 5 | 1 (0x26C0) | 7 | 2 | DIV 5, ELENG 3 (+ MFP 3) | FCAND 5 |
| 0x3000 | 146 | 0x00353900 | `308dc425...6e92` | 5 | 1 (0x3470) | 5 | 2 | DIV 4 | FCAND 5 |

The sizes match the seven `MPG` uploads that ER-102 counted (spike 15.2: 167, 148, 148, 220, 167, 148, 146 to
0x1000, 0x0000, 0x0000, 0x2000, 0x1000, 0x0000, 0x3000). ER-102 run 3 started 3,789 runs at 0x1000 and 273 at
0x2000. **Settled by ER-257 (spike 29):** each of the seven uploads carries exactly the bytes of one `.vudata` copy
(the same SHA-256 as the table, in that order, all at boot), and no other write to micro memory happened in three
runs (Q1). Programs 0x0000 and 0x3000 never ran in boot, title, save room, cave corridor or the NEWGAME cutscene
(Q2).

The instruction mix is matrix transforms (`MULA` / `MADDA` / `MADD` with broadcast), `CLIP` x 12 with `FCAND`,
`MULq` after `DIV` (a perspective divide: reading **Unconfirmed**), `FTOI4` / `FTOI0`, `MAX` / `MINI` clamps and
`ADDi` with I-bit constants. Program 0x2000 adds `ELENG` + `MFP` (reading: lighting or distance: **Unconfirmed**).
The lower side is `LQ` / `LQI` / `SQ` / `SQI` / `ISW`, integer ALU, `XTOP`, one `FCSET`, one `IBNE` and one `B`.
**No program reads MAC or status flags** (`FM*` / `FS*`), and none writes vf0 or vi0.

Structure (program 0x1000; the others are the same with other offsets):

| Pairs | Unofficial label | What it does (reading) |
|---|---|---|
| 0x1000-0x1138 | init | loads a matrix and constants from VU memory 0-7, sets vf17-vf19 / vf24 constants |
| 0x1140 | batch entry | `XTOP vi5`: the VIF1 double buffer chosen for this batch |
| 0x1258-0x1328 | vertex loop | 27 pairs, `IBNE vi11` back to 0x1258; three `SQ` / one `ISW` per pass to the output at vi12 (one vertex per pass: **Unconfirmed**) |
| 0x1330-0x1510 | epilogue | the last pipelined vertices, `XGKICK vi4` at 0x1480 (a short packet), `XGKICK vi4` at 0x1508 (the vertex packet) |
| 0x1518 / 0x1520 | E bit + delay slot | end of the run |
| 0x1528 / 0x1530 | `B 0x1140` + delay slot | where `MSCNT` resumes: the next batch, no init |

## 2. Program identity (item 1)

**How a run starts today.** VIF1 `MSCAL` / `MSCALF` (`ps2_vif1_interpreter.cpp`, `VIF_MSCAL` case) computes
`startPC = imm * 8` and TOP / ITOP, then calls the runtime's `m_vu1MscalCallback`. That callback is a lambda in
`PS2Runtime::syncCoreSubsystems` (`ps2_runtime.cpp`): it sets the D / T enables from `vu0_fbrst` and calls
`VU1Interpreter::execute(vu1Code, 16 KiB, vu1Data, 16 KiB, gs, &memory, startPC, top, itop, 65536)`, then writes
the D / T stop bits into `vu0_vpu_stat`. `MSCNT` calls `VU1Interpreter::resume` the same way. Both end in
`VU1Interpreter::run`, synchronously on the game thread. `execute` calls `resetScheduler` (every queue empty,
`m_xgkick` cleared) and pins vf0. `resume` keeps whatever the previous run left.

**Recognising a program.** Every write to VU1 micro memory goes through `markVU1CodeModified` (`ps2_memory.h`;
VIF `MPG` in `ps2_vif1_interpreter.cpp`, and the EE stores of every width to the VU1 code range in
`ps2_memory.cpp`). That bumps `m_vu1CodeGeneration`. The generated module registers, per program: its window
(VU address, byte size), the window's expected bytes (allowed now that generated code stays outside git) and its
entry points. At the start of each run the dispatcher compares `getVU1CodeGeneration()` with the generation it
last checked. It costs one relaxed atomic load per run. Only when the generation has changed does it `memcmp`
each registered window with the live micro memory (four windows, 4.8 KiB) and record which ones match. A run uses
generated code only if all of these hold:

1. the unit is VU1 and `vuCode == memory->getVU1Code()` (the class also runs VU0 micro mode: `m_vu0.execute` in
   `ps2_runtime.cpp`);
2. `startPC` / `m_state.pc` is a registered entry of a matching window. Entries are the program start (`MSCAL`)
   and the pair after each E bit's delay slot (`MSCNT`: 0x0490, 0x1528, 0x26D0, 0x3480);
3. the entry state is canonical, as in 4.3.

Any other run goes to the interpreter unchanged. The first time a (window, pc) pair misses, one line is logged
with the pc, the generation and the reason (unknown window, window changed, not an entry, state not canonical).
With `PS2X_VU1_RECOMP_DUMP=<dir>` the whole 16 KiB of micro memory is also written there for the generator to
take as input (game data: outside git).

**Partial overwrites.** Each program jumps only inside its own window: every branch target was checked, and there
is no `JR` / `JALR`. The pairs after the final `B` are never reached. So a program's code is valid exactly when
its window's bytes are unchanged. An upload over any part of a window makes the `memcmp` fail, and that program
runs in the interpreter. If a later upload restores the bytes, the next generation check enables it again.
Uploads outside every window change nothing. Micro memory cannot change during a run: VIF1 and the EE are both
stopped while `run` executes, on the same thread.

**Programs not seen at translation time.** These go to the interpreter, logged once. With the dump option a new
program can be added by running the generator over the dump. Until then it stays interpreted.

## 3. Exact arithmetic (item 2)

The target is **the interpreter's results bit for bit**, not the hardware's. VU0 / VU1 float edges on hardware
are still unanswered (`docs/recomp_opcodes.md` 7.6), and the interpreter is the As-Shipped reference of this
port. So the generated code calls the interpreter's own computations, never host floats with a guessed
equivalence. The helpers are transcribed into a new header (`src/lib/vu/ps2_vu1_exact.h`, Unofficial name) as
inline free functions, with explicit operands instead of `m_state` and `m_currentUpperInstruction`. **Built by
ER-258 (spike 30), and the interpreter itself now calls them** (LuciDin's ruling on Q6, Fri 27 Nov 2026: one
implementation). Equality with the original code is proven by a differential test against a frozen copy of the
original bodies (27.6 million cases, 0 differences) and by ER-257's replays (29,185 runs, 0 differences).

| Helper (interpreter source) | What the generated code uses it for |
|---|---|
| `normalizeOperand` (`ps2_vu1_core.cpp`) | every float operand: exponent 0 becomes signed 0, exponent 255 becomes signed 0x7F7FFFFF; only the lanes and operands an op really reads (the interpreter normalises all 12 lanes plus Q and I for every upper op in `execUpper`; reading unused ones has no effect, so they are skipped) |
| `normalizeResult` | Q / P results (`queueQ`, `queueP`), DIV / RSQRT results, the non-exact path of `normalizeFmacResult` |
| `calculateFmacExactResult` | the per-lane "exact" value in `long double` (MSVC: 64-bit `double`, under the run's round-toward-zero), with the op chosen at translation time (no per-lane switch); the same operand order and expression shapes, OPMSUB / OPMULA crossed lanes, the special-group encodings |
| `normalizeFmacExactResult` | lane flags Z / S / U / O from the exact value, and the value overrides (+-0 on zero or underflow, +-0x7F7FFFFF on overflow); `std::signbit` on the exact value (the profile shows a `dsign` library call there) |
| `normalizeFmacResult` | the rule "exact helper if the op has one, else `normalizeResult`", per lane in `dest` |
| `calculateFmacProductSticky` | extra sticky bits of product-sum ops (MADD / MSUB families, OPMSUB): flags of the float product against its exact product |
| `updateFmacFlags` (flag word part) | MAC (Z / S / U / O per lane in bits 0-3 / 4-7 / 8-11 / 12-15) and the status word from the lane flags; nothing when `dest == 0`. The queue-slot part becomes a static commit |
| `commitReadyPipelines` merge rules | at the commit cycle: `status = (status & 0xFF0) \| cur \| ((cur \| extraSticky) << 6)` for an FMAC entry; `status = (status & 0x03F) \| (imm & 0xFC0)` for FSSET; clip word; Q with `status = (status & 0xFCF) \| di \| (di << 6)`; P; VI committed as `static_cast<int16_t>` |
| `queueClip` / `queueFcset` / `queueFsset` side rules | the working clip shift `((w << 6) \| (c & 0x3F)) & 0xFFFFFF` at issue; FCSET clears `writesClip` and FSSET clears `writesStatus` of entries issued in the same cycle |
| `applyDest`, `broadcast` | lane masks; broadcast operand re-normalised (same value) |
| `execUpper` op bodies (`ps2_vu1_upper.cpp`) | the float expressions as written (`acc + vs * bc` as two float operations, no fused multiply-add), MAX / MINI comparisons, ABS `fabs`, ITOF scale divides, FTOI through `vuFloatToInt` (scaled in double, saturated, truncated), CLIP's `exceedsClipPlane` on raw (not normalised) bits with its `limit` rule |
| `execLower` op bodies (`ps2_vu1_lower.cpp`) | address `((vi + imm) * 16) & (size - 1)`; ILW / ILWR lane pick; ISW / ISWR word replication; LQI / SQI / LQD / SQD increments in int16; IADD / IADDI / IADDIU / ISUBIU int16 casts (IAND / IOR / FMAND unclipped until the int16 commit); MTIR / MFIR sign extension; BAL / JALR link `(pc + 16) / 8`; branch targets `& 0x3FFF`; DIV / SQRT / RSQRT results and DI bits; `vuEatan`, `vuEsin`, `vuEexp` and the ESADD ... EEXP formulas; RNEXT / RGET / RINIT / RXOR; XTOP / XITOP `& 0x3FF` |
| `readBranchVi` / `recordViWriteForBranch` | a branch right after a pair that wrote its VI (IALU-type ops, MTIR, LQI / LQD / SQI / SQD) reads the old value |
| `startXgkick`, `progressXgkick`, `finishXgkick` (`ps2_vu1_core.cpp`) | the source wrap `% dataSize`, GIF tag sizes (PACKED, REGLIST rounded to 128 bits, IMAGE and FLG = 3), EOP, the 64 KiB buffer limits and their error stops, the submit (`PS2Memory::submitGifPacket(Path1, ...)`) |
| `run` | `fesetround(FE_TOWARDZERO)` for the whole run (SSE MXCSR and x87); vf0 = (0, 0, 0, 1) and vi0 = 0 re-pinned after every pair; upper before lower; the same-pair shadow rule (`decodeInstructionPair`: a lower op reading the register its upper writes sees the old value; if both write it, the upper wins) |

**Compiler rules for the generated files**, so the host cannot change a bit:

- Compile with the runtime's flags (`/fp:precise`, no `/arch:AVX2`; ER-145 found no FMA under it).
- Use `#pragma fenv_access (on)`: the code runs in round-toward-zero, and without it MSVC may fold constant
  expressions in round-to-nearest.
- Never emit an operation whose operands are all literals. vf0, I and the I-bit immediates are read from state at
  run time, as the interpreter does.
- Add `static_assert(sizeof(long double) == 8)`. The interpreter's flag results depend on `long double` being
  `double` (MSVC). Another compiler would change them, interpreter and generated code alike.

## 4. Timing (item 3)

### 4.1 What is guest-visible in this runtime

A VU1 run is one synchronous call on the game thread. VIF1, the EE, the IOP, `PATH3` DMA and the GS frontend all
wait until it returns (`run` is called from the VIF1 command loop). So no cycle inside a run is visible outside
it. What leaves the run:

- the end state (VF, VI, ACC, Q, P, I, R, MAC, status, clip, pc, the halt / branch bits);
- VU1 data memory;
- the `PATH1` packets: their bytes and their order;
- `vpu_stat`'s D / T bits.

Inside the run, the cycle model changes results through only four channels:

1. reads that do not stall: flags (`FC*`, `FS*`, `FM*`), Q read by upper ops, P by `MFP`, the old-VI branch rule;
2. which store values an in-flight `XGKICK` copies;
3. whether the run hits its 65,536-cycle budget;
4. the final cycle count. That one is internal only: nothing outside `vu/` reads `m_state.cycles` (grep), but
   check mode compares it as a strong test of the schedule.

Every VF, VI and ACC read stalls until its producer commits (`calculatePairReadyCycle` against `m_vfReady` /
`m_viReady` / `m_accReady`), and the latest write wins (`m_vfLatestWrite` sequences). So those reads always see
values in program order. One exception exists in the interpreter: a read the usage tables do not declare. For
example, OPMSUB / OPMULA with a partial `dest` reads lanes of fs outside `dest`; none of the four programs uses
them. The invariant of 5.1 covers it anyway: the generated code reads operands from `m_state` exactly as the
interpreter does, and `m_state` matches the interpreter's at every pair boundary, so such a read gets the same
(possibly not yet committed) value.

| Effect | Guest-visible here? | Resolved |
|---|---|---|
| XGKICK start and transfer vs `PATH3` | Only the packet order and bytes. `PATH3` cannot interleave inside a run (same thread); `PS2Memory::submitGifPacket` / the arbiter see the same calls in the same order | Packet bytes: at run time (lazy copy, 4.4); order: always program order (a second XGKICK waits for the first) |
| XGKICK transfer length / second XGKICK wait | Changes the cycle count and which late stores a packet sees | Run time: when the first packet finishes is known at its issue (pre-scan of the GIF tags: qword k is copied at issue + 1 + 2k, the packet ends at issue + 2K - 1), the wait is `max(0, end - t)`; in all four programs nothing else is pending at that point, so the wait only adds to the cycle counter |
| VIF1 status, FBRST, waits | VIF1 `FLUSH` / `FLUSHE` / `FLUSHA` do nothing and `MSCAL` runs to the end synchronously; FBRST's D / T enables are read at `MSCAL` / `MSCNT` | Unchanged: the callback, VIF1 and `vpu_stat` code stay as they are; generated code is chosen inside `run` |
| E bit end | The delay slot after the E pair runs, then `flushPipelines` commits everything left and finishes the XGKICK | Static, plus the run-time XGKICK finish; final pc = E pc + 16 |
| D / T bits | Not present in the four programs | The generator refuses a program with D / T bits (it stays interpreted); a later program with them could check `dBitEnabled` / `tBitEnabled` at run time |
| Q latency (FDIV 7 / 13), P latency (EFU 11-54), EFU throughput (latency - 1), DIV after DIV, WAITQ / WAITP | Through reads of Q / P | Static. Every Q read (59 in the walked blocks) and `MFP` read (6) is fresh, many exactly at the latency (a `MULq` 7 pairs after its `DIV`, an `MFP` 18 after its `ELENG`): an off-by-one would flip them, so the schedule must be exact |
| Flag latency (MAC / status / clip +4) | Through `FCAND` | Static. Every `FCAND` read (32 in the walked blocks; 5 instructions per program) is fresh, some exactly 4 pairs after their `CLIP` |
| Branch delay slots | Yes (the delay slot always runs) | Static; a branch in a delay slot (the interpreter drops the first target) is refused by the generator (none present) |
| Integer-register hazards | VI writes latency 1, `ILW` / `ILWR` 4, `LQI` / `LQD` VI 1; the old-VI branch rule | Static. The walk found no branch that reads a VI written by the pair before it |
| Pipeline stalls | Through the cycle count only | Static: 0-2 stall cycles per block (table 4.2) |
| The 65,536-cycle budget | A run that long stops mid-program (never seen: ER-102) | Run time: check at each block start (`cyc + blockCycles <= budgetEnd`, else bail out at that block) and before the dynamic XGKICK wait |
| XGKICK errors (packet over 64 KiB, a tag past the buffer) | Stops the run | Run time: the pre-scan at XGKICK issue finds them; then bail out before the XGKICK pair, and the interpreter reproduces the stop |
| Reserved encodings, flag / queue overflow | Stop the run | Statically absent (refused by the generator if present); the queues cannot overflow at these issue rates (flags: at most 2 entries per cycle x 4 cycles = 8 slots) |

### 4.2 The static walk

`er139_vu_sched.py` implements the interpreter's usage decode (`decodeUpperUsage`, `decodeLowerUsage`), the
same-pair rules (`decodeInstructionPair`), the stall rule (`calculatePairReadyCycle`), `markPairWrites` and the
queue latencies. It walks each program from both kinds of entry over all branch outcomes, keyed by
(block start, pending state). Results:

| Program | (block, state) specialisations | `MSCAL` to the first loop test | `MSCNT` to the first loop test | Loop pass | Epilogue to the E delay slot | Cycles between the two XGKICKs | First packet length with no wait |
|---|---|---|---|---|---|---|---|
| 0x0000 | 5 (one per block) | 94 (2 stalls) | 2 + 60 (2 stalls) | 24 (1 stall) | 55 (1 stall) | 8 | K <= 4 qwords |
| 0x1000 | 5 | 102 (0) | 2 + 62 (0) | 27 (0) | 63 (0) | 17 | K <= 9 |
| 0x2000 | 5 | 142 (2) | 2 + 74 (2) | 37 (0) | 79 (1) | 11 | K <= 6 |
| 0x3000 | 5 | 93 (0) | 2 + 53 (0) | 18 (0) | 52 (1) | 11 | K <= 6 |

The "first loop test" includes the first pass of the loop. A run costs about prologue + pass x (passes - 1) +
epilogue + the tail of the second packet's transfer (2 cycles per qword after the E delay slot). What is pending
at the loop head is the same on every pass. For example, in 0x1000: vf20 1 cycle, vf25 3 cycles, two clip entries
2 and 3 cycles. At the second `XGKICK` nothing is pending. Only the `XGKICK` is still active at the E end.
The four programs are hand-scheduled to the cycle: no stalls in the hot loop, and reads exactly at the latency.

### 4.3 The entry state

`execute` always starts from the canonical state: every queue empty, `m_xgkick` inactive, `m_stopRequested`
false. `resume` (`MSCNT`) starts from what the previous run left. After an E-bit end that is canonical too:
`flushPipelines` empties everything, every ready cycle is at or below `m_cycle`, the branch backup is false after
the delay slot's NOP, and `m_workingClip == m_state.clip`. The dispatcher checks this cheaply (`!m_stopRequested &&
!pipelinesPending() && !branchPending && !haltAfterDelaySlot && !m_viBranchBackupValid`). Otherwise, for example
after a budget stop or a reserved-instruction stop (where `resume` exits at once, since it does not clear
`m_stopRequested`), the interpreter runs.

### 4.4 XGKICK in the generated code

The generated code uses the interpreter's own `m_xgkick` struct, so a bail-out needs no conversion. At issue it
does what `startXgkick` does, then pre-scans the packet's GIF tags in VU memory as they are now. That gives the
total qword count K, the finish cycle `issue + 2K - 1`, and the error checks. The copy is lazy but follows the
interpreter's rule: qword k at cycle `issue + 1 + 2k`, after that cycle's commits. The generated code catches up:

- before any store that commits while the packet is in flight: copy every qword whose cycle is earlier than the
  store's commit cycle, then commit the store;
- at the second `XGKICK`;
- at the run end (the flush), where it copies the rest and submits.

If a store lands in the not-yet-copied part of the packet, the generated code redoes the pre-scan from the copy
position. If the packet is now malformed, it bails out at the next pair boundary. The generator emits this check
only for stores that can execute while an `XGKICK` is active (a handful per program, all in the epilogue). The
submit order is the same as the interpreter's (packet 1, then packet 2, both inside the run, under
round-toward-zero).

## 5. Code shape (item 4)

### 5.1 The invariant

**At every pair boundary the generated code's state equals the interpreter's at the top of its run loop.** That
state is:

- `m_state` (every field);
- VU1 data memory;
- `m_cycle`;
- `m_xgkick`.

Pending results are not in `m_state` yet. They are in locals (values, flag words, Q, P) whose commit point the
generator knows. Writing them at the commit cycle, rather than at issue, costs nothing (a store at a later
point). It makes a bail-out trivial and lets check mode compare state at any block boundary, not only at the run
end.

**The tight path's form (ER-379, `runHomes`; section 11.2's weaker invariant):** at every exit that hands the state to
other code (a bail-out stub, the run end) the interpreter's whole state is exact (`m_state` every field, data memory,
`m_cycle`, `m_xgkick`, every queue slot, every bookkeeping field); at every runtime call during the run data memory,
`m_cycle` and `m_xgkick` are exact; in between, the guest registers live in locals, the bookkeeping is carried in the
walk's state and a MAC nothing can read is not computed. The `--debug-bail` build makes every pair boundary an exit, so
it still checks the state at every pair boundary.

### 5.2 Generated code

One C++ function per program; illustrative only, the final API is for build card ER-139b to settle:

```cpp
// vu1gen_1000.cpp (generated, outside git)
#pragma fenv_access (on)
Vu1Exit vu1gen_1000(Vu1Ctx &c, uint32_t entry) {
    VU1State &s = *c.st; uint8_t *mem = c.data; uint64_t cyc = c.cycle;
    float pv20[4], pv25[4]; uint32_t pclip_a, pclip_b; ...      // pending values with static commit points
    switch (entry) { case 0x1000: goto B1000; case 0x1528: goto B1528; default: return Vu1Exit::NotHandled; }
B1258:                                                          // vertex loop, its single entry state
    if (cyc + 27 > c.budgetEnd) return c.bailout(cyc, kState_B1258, pv20, pv25, pclip_a, pclip_b);
    // 1258  MULAx.xyzw ACC, vf8, vf22x | NOP
    { /* exact helpers, op fixed; ACC result kept until its commit at +1; flag entry kept until +4 */ }
    // commit point: vf20 (issued in the previous pass) becomes visible here
    std::memcpy(s.vf[20], pv20, 16);
    ...
    { bool taken = (int16_t)s.vi[11] != (int16_t)s.vi[0];       // 1320 IBNE vi11, vi0 (old-VI rule resolved statically)
      /* 1328 delay slot: CLIP ... | LQ ... */
      cyc += 27; if (taken) goto B1258; }
    ...
}
```

- **Blocks**: one label per (block start, entry state). The four programs need exactly one each (4.2). The
  generator keeps a worklist over (block, state) for future programs and caps it at 8 states per block. Past the
  cap the edge ends in a bail-out.
- **A pair**: the upper op into temporaries, then the lower op with the same-pair rules, then the static commits
  due in the next cycle, in the interpreter's order: flag entries by issue order, then FDIV, EFU, stores, VF, VI,
  ACC (`commitReadyPipelines`). A stall is just its commits plus the cycle count.
- **Branches**: the condition is evaluated at the branch pair, the delay slot runs, then `goto`. Loops stay C++
  loops through labels, and the trip count comes from the data.
- **Run end**: commit what is pending in cycle order, finish the `XGKICK` (the submit), set `m_cycle`,
  `m_state.cycles`, `pc`, and clear `ebit` / `haltAfterDelaySlot` as `run` does.
- **Bail-out stubs**: one per block entry and per pre-`XGKICK` point. Each fills the interpreter's queues from the
  locals and calls the interpreter's loop for the rest of the run:
  - `m_flagPipeline` with issue / ready cycles, mac, status, extraSticky, clip and the writes-flags, in issue
    order; `m_fdiv`; `m_efu`; `m_efuResourceReady`;
  - `m_vfWritePipeline` / `m_viWritePipeline` with fresh increasing sequences and the `*LatestWrite` arrays;
  - `m_vfReady` / `m_viReady` / `m_accReady` set to `cyc + remaining` for pending lanes, 0 elsewhere;
  - `m_workingClip`, the branch backup, `m_nextCommitCycle = 0` (forces a scan).

  At a pair boundary no store or ACC write is ever pending (both latency 1).

### 5.3 How it plugs in

- **Call site**: inside `VU1Interpreter::run` (`ps2_vu1_core.cpp`), right after `fesetround(FE_TOWARDZERO)`. That
  is one place for both `MSCAL` (`execute`) and `MSCNT` (`resume`), inside the rounding mode, and leaves the
  callbacks in `ps2_runtime.cpp` and VIF1 untouched. The loop body of `run` moves unchanged into a member
  (`runLoop(budgetEnd)`, Unofficial name) that the bail-out calls. That is the only edit to the original path, and
  `PS2X_VU1_RECOMP=0` runs it as before.
- **Registry**: a runtime header (`include/runtime/ps2_vu1_recomp.h`, Unofficial name) declares the context
  (`VU1State &`, data pointer, `m_cycle`, the `m_xgkick` struct, `budgetEnd`, submit and bail-out hooks) and a
  register function. The generated files compile into the game target, like the EE C++ in `src/runner/`, so the
  runtime library stays game-independent. They get `/Ob2` per source (the runner uses `/Ob1`) and register their
  programs from one generated `vu1_register.cpp`. Without generated files nothing is registered and every run is
  interpreted.
- **Switch**: `PS2X_VU1_RECOMP` (`1` on, unset / `0` original, `check`; built by ER-258, spike 30, with unset = off
  until Q8 is answered). Optional
  `PS2X_VU1_RECOMP_PROGRAMS=<mask>` limits which programs run generated code. The default is the programs that
  check mode has covered (5.4); programs never seen run (0x0000, 0x3000 so far) stay interpreted until a check run
  covers them.

### 5.4 Generator home, regeneration, git

The generator lives in **Recomp `tools/recomp/vu1recomp/`** (Python, run with `..\Decomp\.venv`; standard library
only), not in ps2xRecomp:

- ps2xRecomp is upstream's MIPS-to-C++ translator, a different ISA;
- a VU translator there would be a large patch to carry against upstream;
- the static scheduler is easier to write and test in Python.

The risk of a second decode table is closed mechanically. The generated code embeds, per pair, the usage summary
the generator assumed (pipeline, latencies, read / write masks, shadow rule). At registration the runtime compares
it with the interpreter's own `decodeInstructionPair` through a small accessor the patch adds. On any difference
the program is refused and the difference logged.

- **Input**: the original ELF (`..\Decomp\disc\extract\SLUS_200.15`, as the other scripts use the decomp's
  paths), reading the `.vudata` load copies through `.DVP.ovlytab`. Micro-memory dumps (`PS2X_VU1_RECOMP_DUMP`)
  are an optional extra input.
- **Output**: `C:\rs\recomp\game_build\ps2xRuntime\src\runner_vu1\` (one `.cpp` per program, `vu1_register.cpp`,
  a report listing blocks, states, cycles, refused programs and why).
- **Regenerating**: whenever the generator, the runtime patch or the interpreter changes. The build card adds a
  step to spike section 6 and to `build_game.bat`.
- **Git**: the generator and the runtime patch go in git (our code, GPL-3.0). **The generated C++ and every
  listing stay outside git** (LuciDin's ruling above). They are derived from the game's code, like the EE C++.

## 6. Proof (item 5)

### 6.1 The proof chain

| # | Proof | What it shows |
|---|---|---|
| 1 | Generator report and the registration decode check | Every pair decoded as the interpreter decodes it; nothing refused in the four programs |
| 2 | Differential helper test (new `ps2xTest/src/ps2_vu1_exact_tests.cpp`) | For every op the helpers cover: the interpreter runs a three-pair program (op; NOP; E) over random and edge operands (exponents 0, 1, 0xFE, 0xFF, denormals, +-0, +-max, all `dest` / `bc`, Q and I edges), and the helper's result bits, MAC, status and clip after the flush must be equal; millions of cases per op class; also the existing 48 `ps2_vu1_tests.cpp` programs run through the generator where it accepts them |
| 3 | **VU1 run capture + offline replay** (ER-139a): `PS2X_VU1_CAPTURE=<folder>` records per run the entry kind, pc, VU1 state, 16 KiB VU data and the code generation, then the outputs (state, data, cycle count, every PATH1 packet); `er139_vu1_replay` (a CMake target like `er142_gs_replay`) replays each run through the interpreter and through the generated code | The interpreter replays its own live results (capture sanity); the generated code gives the same outputs on thousands of real runs; ms per run per program, offline and deterministic |
| 4 | The same replay built with `-DPS2X_RUNTIME_LTCG=ON`, and with `PS2X_RUNTIME_AVX2` | **ER-145's follow-up**: the interpreter (and the generated code) give the same bits under LTCG and AVX2. If 0 differences, LTCG goes on in `tools/recomp/build_game.bat`. LuciDin decides, weighing ER-254's 12% slower FromSoftware logo on the GS side |
| 5 | **Live check mode** `PS2X_VU1_RECOMP=check` | Per run, on the real objects, the interpreter drives the guest (as-shipped behaviour even while checking); the generated code runs on a shadow (a copy of `m_state` and VU data, a second interpreter object for bail-outs, PATH1 packets captured instead of submitted); compared: every `m_state` field, `m_cycle`, all 16 KiB of VU data, packet count, sizes and bytes; the first difference is logged (program, entry, run number, field / lane / address / packet and offset), with counters per program and entry, and a summary every 10 s |
| 6 | GS level | Byte-identical PATH1 packets in the same order mean the GS input is the same, and ER-141 / ER-142 show the GS output follows from its input. A differing packet is written out as two one-packet ER-142 captures so `er177_gs_diff.py` names the GIF tag and register. A live GS capture made with the generated code on, replayed with `er142_gs_replay`, must equal its live VRAM and frames. ER-207's per-packet GIF path is not needed (check mode already knows which packets are PATH1) |

### 6.2 Done criteria for the build

- 0 differences in proofs 2-5.
- Check mode over this named set of runs, LuciDin driving, `p.ps2` as card 2:
  - boot: logos, opening FMV, title;
  - NEWGAME and its opening cutscene (both parts);
  - CONTINUE with gameplay: save room, cave corridor, beach;
  - a camera turn;
  - combat (an attack sequence);
  - the pause menu;
  - walking between two areas (a load).
- Every enabled program and entry must have a nonzero run count in check mode.
- Then LuciDin's look at the default-on build, and his yes for default on (as ER-104).

## 7. Expected speed (item 6; every figure here is an estimate, **Unconfirmed** until build card ER-139a / c measures it)

**Where the interpreter's time goes.** ER-141's corridor profile (run 3, `work_er141\logs\r3_samples.txt`, 30 s,
GS thread on), re-read for this design: 5,992 of 7,003 game-thread samples (85.6%) have a `VU1Interpreter` frame.
Split by innermost `VU1Interpreter` function:

| Part | Functions (share of VU1 samples) | After recompilation |
|---|---|---|
| Cycle model, 52.4% | `commitReadyPipelines` 24.5, `run` 11.1, `calculatePairReadyCycle` 8.9, `queueVfWrite` 3.3, `markPairWrites` 2.5, `queueViWrite` 1.5, `queueClip` 0.4, `resetScheduler` 0.2 | almost gone: static commits, one cycle counter per block (about 5% of it left) |
| XGKICK copy, 1.7% (self) | `progressXgkick`: a byte loop with a modulo per byte | qword copies (about 10% left) |
| GS frontend under XGKICK, about 3.5% | samples under `progressXgkick` (`finishXgkick` inlined), other than its own | unchanged |
| Exact arithmetic, about 42% | `execUpper` 9.5, `normalizeOperand` 8.0, `calculateFmacExactResult` 7.2, `updateFmacFlags` 5.6, `calculateFmacProductSticky` 3.6, `execLower` 3.1, `normalizeFmacExactResult` 2.8, `normalizeFmacResult` 1.4, the rest under 1 | phase 1 (helpers as transcribed, specialised per op, inlined, unused lanes and operands skipped): 25-40% of it left; phase 2 (proven faster flag paths and SIMD lanes, optional card): 10-15% left |

**Factor.** Phase 1 keeps 17-23% of VU1's time, so VU1 runs **about 4.3-5.9x** faster. Phase 2 keeps 10.5-12.6%,
so **about 8-9.5x** faster. Per program: 0x1000 dominates (gameplay and the cutscene), 0x2000 is about 7% of runs
(ER-102 run 3), and 0x0000 / 0x3000 have not been seen. The factor is about the same for each, since all four
have the same op mix. The vertex loop costs 27 / 37 / 24 / 18 VU cycles per pass for 0x1000 / 0x2000 / 0x0000 /
0x3000. Runs per frame (Q3, **settled by ER-257**, spike 29): 640 in the save room (ER-104's figure), 1,488 in
the cave corridor, about 2,220 in the NEWGAME cutscene's heavy part; the "about 250" from the XGKICK rate does not
hold (two XGKICKs per run were confirmed, so the corridor makes about 2,976 per frame).

**The game thread afterwards.**

- Busy ms per frame now (spike 25.4, run 1): save room 38.2, corridor 86.9, beach 132.6, NEWGAME cutscene heavy
  part 126.1.
- VU1 share of busy time: about 91%. The 85.6% of samples above, out of 94% busy samples (6% guest idle, spike
  23.3).
- GS-thread ms per frame (same table): 15.7 / 18.9 / 27.1 / 56.9.
- The frame costs about max(game thread, GS thread) (spike 23.3) and steps to 60/n FPS.

| Scene | Game thread now (VU1 / rest) | Phase 1 (4.3-5.9x) | Phase 2 (8-9.5x) | GS thread | Likely FPS after phase 1 / 2 |
|---|---|---|---|---|---|
| Save room | 38.2 (34.8 / 3.4) | 9.3-11.5 | 7.1-7.8 | 15.7 | 60 / 60 (only if the GS stays under 16.7 ms) |
| Cave corridor | 86.9 (79.1 / 7.8) | 21.2-26.2 | 16.1-17.7 | 18.9 | 30 / 30 (GS-bound) |
| Beach | 132.6 (120.7 / 11.9) | 32.4-40.0 | 24.6-27.0 | 27.1 | 20-30 / 30 |
| NEWGAME cutscene, heavy part | 126.1 (114.8 / 11.3) | 30.8-38.0 | 23.4-25.7 | 56.9 | 15 / 15 (GS-bound) |

So ER-139 takes the game thread from 2-8x over budget to about 1-1.6x (phase 2: at or near the 16.7 ms budget in
the corridor). Beyond that the frame is GS-bound: 60 FPS everywhere also needs ER-144 (exact compute-shader GS),
or ER-252 (band-parallel rasteriser), and the non-VU1 game-thread work on the beach (about 12 ms, not profiled).
That the GS share of PATH1 parsing stays on the game thread is part of these figures.

## 8. Build plan and risks (item 7)

One recomp card at a time. All of them touch `game_build` and the VU1 runtime, so none can run beside another
recomp card. No step needs a fan-out: one generator handles four small programs, and a Thursday / Friday Ultracode
batch is not worth it here.

| Card | Model | Files | Done when |
|---|---|---|---|
| **ER-139a: VU1 run capture and offline replay** (the ER-142 pattern for VU1) | Opus, medium (clear scope; Ultracode off) | new local patch `er139_vu1_capture.patch`: a capture hook in `VU1Interpreter::run` (entry / exit) and a packet tap in `finishXgkick`, a new `vu/er139_vu1_capture.cpp` / `.h`, CMake target `er139_vu1_replay` (not built by default); `tools/recomp/build_vu1_replay.bat`, `tools/recomp/ER-139_vu1_capture.md`, a spike section, `patches/README.md` row; captures to `E:\Claude\Project Ringsmith\captures\vu1\` | Three scenes captured (save room, corridor, NEWGAME cutscene; LuciDin drives; run table); every captured run replays through the interpreter to its recorded outputs (0 differences); runs, cycles and ms per run per program and entry printed; the `MPG` window bytes logged (Q1); the replay built with LTCG and with AVX2 gives 0 differences (the interpreter half of ER-145's question) |
| **ER-139b: runtime side and exact helpers** (**done: ER-258, Fri 27 Nov 2026, spike 30; phase-1 benchmark 5.0x, go**) | Opus, high (Ultracode off) | new patch `er139_vu1_recomp_rt.patch`: `src/lib/vu/ps2_vu1_exact.h` (the helpers of section 3), `include/runtime/ps2_vu1_recomp.h` (context, registry, switch), `ps2_vu1_core.cpp` (dispatch in `run`, the `runLoop` move, the decode accessor, bail-out materialisation, check mode with the shadow), `ps2xTest/src/ps2_vu1_exact_tests.cpp`; the replay tool learns to run generated programs | Differential tests: 0 differences (counts written down); with nothing registered, ER-139a's captures replay identically under `PS2X_VU1_RECOMP` = 0 / 1 / check; a hand-written test program with a forced bail-out at a block start and before an XGKICK finishes in the interpreter with 0 differences; a micro-benchmark of the specialised helpers against the interpreter's per op (measures section 7's phase-1 factor before the generator is written: a go / no-go point to report) |
| **ER-139c: the generator and the four programs** (**done: ER-259, Fri 27 - Sat 28 Nov 2026, spike 31: the two programs that run, 0x1000 and 0x2000, 0 differences everywhere, live VU1 3.3-3.5x, default on by LuciDin's yes**) | Opus, high (Ultracode off; xhigh only if a timing difference resists a round) | `tools/recomp/vu1recomp/` (decode, static scheduler grown from `er139_vu_sched.py`, validation, C++ emitter, report), `tools/recomp/ER-139_vu1_recomp.md`, CMake glob for `src/runner_vu1/` (in patch b or a small patch c), spike section 6 regeneration step, `build_game.bat` step | The four programs generated (or refused with a reason); ER-139a's captures replay through the generated code with 0 differences; live check mode over 6.2's run set: 0 mismatches with nonzero counts per enabled program and entry; busy ms per frame measured in the three spots and the cutscene; LuciDin's yes for default on; then the LTCG replay and ruling (`build_game.bat`) |
| ER-139d (optional, after c, only if c's gain is short) (**done: ER-260, Sat 28 Nov 2026, spike 34: SSE2 fast paths for FMAC / MAX / MINI / FTOI, 0 differences in every proof, translated VU1 2.8-3.0x faster in replay, 2.7-2.8x live; corridor 30 -> 40 FPS, beach 20 -> 30; default on by LuciDin's yes**) | Opus, high; Fable if the proof strategy resists (Thursday / Friday) | `ps2_vu1_exact.h` fast paths, the generator's emitter, tests | Cheaper flag computation (operand-exponent guards so U / O cannot occur, Z / S from the exact residual) and SIMD lanes, each proven equal to the phase-1 helper by exhaustive tests on reduced domains plus random tests; check mode 0 mismatches; ms measured |

**Risks, highest first:**

1. **An exactness slip in the timing model** (an off-by-one in a commit or stall rule). The programs read Q and
   clip exactly at the latency, so any slip shows. Check mode and the replay catch it at once. Compare at every
   block boundary during development to find the first bad pair.
2. **The gain is smaller than estimated.** The exact arithmetic is 42% of today's time, and the generated code
   keeps it. ER-139b's micro-benchmark measures it before the generator is built, and ER-139d is the fallback.
   **Measured by ER-258 (spike 30.3): 5.0x on a synthetic block with the vertex loop's op mix** (the kernel leaves
   out the cycle bookkeeping, the XGKICK copy and pending-value copies, so ER-259's factor will be lower).
3. **The compiler changes FP bits** (constant folding under round-toward-zero, LTCG, AVX2): `fenv_access`, no
   all-literal operations, replays under each configuration.
4. **Untested rare paths**: the budget stop, XGKICK errors, `MSCNT` after an abnormal stop, stores into an
   in-flight packet. All of them bail out into the interpreter. Mutated captures in the replay (as `er177_gs_diff
   mutate`) exercise them.
5. **Programs never seen live** (0x0000, 0x3000) or uploaded later: they stay interpreted until check mode covers
   them; unknown uploads are logged and can be dumped.
6. **Drift when PS2Recomp is updated**: a change to the interpreter's semantics would silently split it from the
   transcribed helpers. The decode check at registration, the differential test in `ps2x_tests` and check mode
   catch it; regenerate after any update.
7. **Check-mode cost** (a shadow run and a 16 KiB copy per run): acceptable for a proof mode, not for play.

## 9. Open questions (item 8)

| # | Question | What would settle it |
|---|---|---|
| Q1 | Do the seven `MPG` uploads carry exactly the four `.vudata` copies (and nothing else uploads VU1 code later in the game)? | **Answered by ER-257 (spike 29.3): yes.** In all three runs the seven uploads (all at boot, VBlank tick 0, before the first VU1 run) have the SHA-256 of the four `.vudata` copies (0x1000, 0x0000, 0x0000, 0x2000, 0x1000, 0x0000, 0x3000); the bytes sit once in RDRAM, at the `.vudata` load addresses; the VIF data was a DMA copy, not RDRAM itself. No later change of micro memory by any writer (VIF `MPG` or EE store) in boot, title, save room, corridor or the NEWGAME cutscene. Other scenes (world map, later areas) not covered; the registration `memcmp` keeps the design safe there |
| Q2 | Do programs 0x0000 and 0x3000 ever run, and where (a scene, a menu, the world map)? | **Answered for the scenes run (ER-257, spike 29.3): never.** 23 ten-second statistics windows over three runs (boot, logos, FMV, title, CONTINUE, save room, cave corridor, NEWGAME cutscene) show only 0x1000 and 0x2000, entries 0x1000 / 0x1528 and 0x2000 / 0x26D0. Not covered: combat, menus, the world map, later areas (ER-259's check-mode run set) |
| Q3 | Runs per frame, passes per run, cycles per run per scene (the 640 vs about 250 runs per frame discrepancy) | **Answered by ER-257 (spike 29.4):** runs / VU cycles / VU1 ms per frame: save room 640 / 292,038 / 34.7, cave corridor 1,488 / 692,771 / 82.9, NEWGAME cutscene 2,221 / 1,156,949 / 139.7 (live; the replay within 3%). Mean cycles per run 416-521 (0x1000 `MSCNT`, range 142-2,023), 592 (0x2000 `MSCNT`, 170-2,621); two packets per run. ER-104's 640 is the save room; "about 250" does not hold. Passes per run were not counted (an estimate from the cycle model, about 10-14 for the mean run, is **Unconfirmed**) |
| Q4 | Does the second XGKICK ever wait (first packet longer than 4 / 9 / 6 / 6 qwords), and does any store land in an in-flight packet? | **ER-259 (spike 31.4): neither, in the 29,185 replayed runs** (0 waits, 0 overlap bail-outs); other scenes Unconfirmed. The generated code handles both exactly either way |
| Q5 | Are the interpreter's VU1 results the hardware's? Out of scope for ER-139, which reproduces the interpreter (As-Shipped of this port). ps2autotests has VU1 micro-mode tests (`tests/vu/`: clip, EFU, branches, FDIV timing) | A separate accuracy card comparing the interpreter with those expected files (ER-169's method); any fix to the interpreter then needs the same change in the helpers |
| Q6 | Should the interpreter later call the shared `ps2_vu1_exact.h` itself (one implementation instead of a proven transcription)? | **Ruled by LuciDin (Fri 27 Nov 2026, about 14:40 Eastern): yes, shared.** Done by ER-258 (spike 30): 0 differences against a frozen copy of the original bodies and in ER-257's replays; the interpreter's replay is about 20% faster |
| Q7 | LTCG default on? | ER-139a / c replay under LTCG with 0 differences, then **LuciDin's ruling** with ER-254's 12% GS cost on the logo |
| Q8 | Default on for the generated VU1 code? | **Ruled by LuciDin (Sat 28 Nov 2026, about 04:20 Eastern): yes, default on**, after ER-259's live check (16 million runs compared in check mode, combat / camera / pause menu through captures, 0 mismatches). `PS2X_VU1_RECOMP` unset = the generated code, `0` = the interpreter (patch 23) |
| Q9 | Can anything outside a run observe VU1's MAC / status / clip (and so could dead-flag work ever be skipped)? | Reading so far: nothing outside `vu/` reads them (grep), and the programs never read MAC / status. But skipping them would change the end state, so the design keeps them exact. Only a deep judgement call, with LuciDin's ruling, could relax it. **Not proposed**; it could go to a Thursday / Friday Fable session if phase 2 is still short of the budget |
| Q10 | Can phase 2's cheaper flag paths be proven for all inputs (two-operand float functions cannot be tested exhaustively)? | **Answered by ER-260 (spike 34): yes, without exponent guards.** The fast paths run the same IEEE operations packed (a packed SSE operation equals the scalar one per lane under the same MXCSR) and turn the flag branches into exact masks; tested exhaustively (normalisation and FTOI over all 2^32 inputs, two-operand ops over 2^32-pair domains covering every sign and exponent) and on 132 million random cases, 0 differences, host MXCSR bits included; no Fable session needed |

## 10. Evidence, files, and what is not verified

| File | What |
|---|---|
| `tools/recomp/er139_vu_dump.py` (in git, our code) | disassembles the four programs from the ELF's `.vudata` load copies with the interpreter's decoding, writes listings and counts (outputs are game data: `C:\rs\recomp\work_er139\out\`, never commit) |
| `tools/recomp/er139_vu_sched.py` (in git) | the static timing walk of 4.2 (the interpreter's usage, stall and latency rules, transcribed); the starting point for the generator's scheduler |
| `C:\rs\recomp\work_er139\out\listing_*.txt`, `stats.txt`, `sched.txt` | the listings and results (game data, outside git) |
| `C:\rs\recomp\work_er141\logs\r3_samples.txt` | ER-141's corridor profile, re-read for section 7 |

**Not verified / Unconfirmed / Unofficial:**

- Nothing is built or run. Every speed figure in section 7 is an estimate. The phase-1 / phase-2 "share left"
  values are judgements from the profile, not measurements.
- The static walk is a Python transcription of the interpreter's rules, cross-read against the code but not tested
  against the interpreter itself. ER-139c's report and check mode test it.
- That the seven uploads are these four copies (Q1); that 0x0000 / 0x3000 never run (Q2); the runs per frame (Q3).
- The readings of what the programs do ("matrix transform", "perspective divide", "lighting", "one vertex per
  pass", "a short packet" first) are **Unconfirmed**. The labels init / batch entry / vertex loop / epilogue are
  **Unofficial**.
- That nothing reachable from `submitGifPacket` touches VU1 state during a run was read, not traced, through the
  GIF arbiter and GS frontend.
- `ps2x_tests` not run.

## 11. ER-365: the generated code's next step (design; Sun 6 Dec 2026)

Written by ER-365 (Opus 5.5, high, Ultracode off), Sun 6 Dec 2026, from 07:06 Eastern. **Design only: nothing is
built or run, no runtime or generator file changed, no game run, no GPU work.** Read: this document, spike sections
31 (ER-259), 34 (ER-260), 50 (ER-357) and 51 (ER-273), `tools/recomp/ER-139_vu1_recomp.md`, the generator
(`tools/recomp/vu1recomp/`), the runtime (`game_build` `include/runtime/ps2_vu1.h`, `ps2_vu1_recomp.h`,
`src/lib/vu/ps2_vu1_core.cpp`, `ps2_vu1_recomp.cpp`, `ps2_vu1_exact.h`, `ps2_vu1_fast.h`) and the generated
program 0x1000 (`src/runner_vu1/vu1gen_1000.cpp`). One measurement was taken, read-only: the compiled object of the
generated program as the current build holds it (`out\game\...\ps2_runner_vu1.dir\src\runner_vu1\vu1gen_1000.cpp.obj`,
compiled Sun 29 Nov 2026 23:09, after its source and the VU headers it includes last changed) was copied to a scratch folder and disassembled with `dumpbin /disasm`; the listing is game-derived
and stays outside git (this session's scratchpad, not kept). Names introduced here (the tight path, `runTight`,
`PS2X_VU1_TIGHT`, `PS2X_VU1_BULK`, `xgkickBulk`, `finishBulk`, value homes) are **Unofficial**.

### 11.0 Short answer

- **The premise needs one correction.** The generated vertex loop makes **no runtime call at all**. The per-cycle
  calls into the runtime happen only after the loop: the epilogue catches the first packet's transfer up in chunks
  (`Ctx::xgkickCycles(n)`, about 11 call sites on a run's path, each running `progressXgkick` n times, once per VU cycle),
  and the E end calls `Ctx::flush()`, which is `flushPipelines`: one `advanceOneCycle` per VU cycle (a full
  `pipelinesPending` scan of about 50 queue slots, a commit check and a `progressXgkick`) until the vertex packet's
  transfer ends. That is ER-357's "pipeline flush" (0.4-0.8 ms per frame) plus part of the XGKICK path.
- **The 7-11.5 ms block is the generated code's own body.** Program 0x1000's vertex loop compiles to about 3,800-3,950
  instructions per pass of 27 pairs (about 140 per pair); 86 of them are packed arithmetic. The rest is overhead the
  translator can remove with every result exact:
  - **33-70 calls per pass to helpers MSVC did not inline** (`reverseNibbles`, `normalizeOperand`, `statusAfterFmac`,
    `lsuAddress`, `clipFlags`, `clipShift`): `runT<1>` is about 40,000 instructions, past MSVC's inlining budget, so
    small `inline` / `constexpr` helpers stay calls (the `__forceinline` `vu1f` helpers themselves were inlined);
  - **double constants rebuilt at run time** (a float constant loaded, converted and duplicated at every FMAC site):
    `#pragma fenv_access (on)` forbids folding the conversions;
  - **guest state kept in memory**: every commit writes `s.vf` lane by lane (four 4-byte stores, then a 16-byte
    load by the next reader: a store-forwarding stall on current Intel cores, **Unconfirmed** as a cost here), `s.mac` / `s.status` / `s.acc` at every commit, and every
    VU data store goes through a `uint8_t *`, which may alias anything, so the compiler reloads state after it; 439-583
    stack references per pass;
  - **about 100 bookkeeping stores per pass** (ready cycles and latest-write marks, per lane, at every loop
    back-edge), although only their values at the loop's exit or at a bail-out can ever be read.
- **Design: three build cards, all exact (ER-259's rule), each behind its own switch with the current path kept.**
  1. **Bulk XGKICK and a bulk run end** in the runtime (`Ctx::xgkickCycles` loops over qwords, not cycles; `Ctx::flush`
     with only the XGKICK pending copies the rest and sets the exact end cycle). No generator change. This is also
     ER-273's "n XGKICK cycles" member, and it needs **no new member in `ps2_vu1.h`**: `vu1rc::Access` is already a
     friend of `VU1Interpreter`, so the 3,610 generated EE files do not rebuild. Estimate **-0.3 to -0.8 ms** per
     frame at the dips.
  2. **The tight path, part 1**: a third generated function per program (`runTight`), the same ops as ER-260's
     `runT<true>` but with every helper force-inlined and the double constants as bit patterns. Estimate **1.1-1.25x**
     on the generated-code block.
  3. **The tight path, part 2**: guest state in C++ locals (`__m128` per VF register, plain integers for VI, flags,
     Q, P), written to `m_state` only where other code can see it (bail-outs, the run end); the bookkeeping sunk out of
     the loop to its exits; MAC computed only where it can be read. Estimate **1.15-1.4x** on what is left.
  - Cards 2 and 3 together: **1.25-1.75x on the block, -1.4 to -4.9 ms** per frame at the dips; with card 1,
    **-1.7 to -5.7 ms** (planning figure about -3.5 ms). All **Unconfirmed**; ER-357 had 1.2-1.5x, -1.5 to -4 ms.
- **Proof** for every card: the 13 VU1 captures replayed with the new path on, off and in check mode (0 differences,
  every run translated), forced bail-outs at random pair boundaries (the stubs now materialise from locals), budget
  stops (the sunk bookkeeping), ER-260's random and exhaustive helper tests with MXCSR bits for any new helper form,
  a disassembly comparison showing `runT<0>` / `runT<1>` compile to the same code as before (the original paths kept),
  a live check run and a live A / B at the dip spots. The GS replay matrix cannot see any of these changes (it feeds
  GS packets directly) and is not needed; the packets are compared byte for byte by the replays and check mode.

### 11.1 Where the time goes now

**What runs per VU1 run** (program 0x1000, `MSCNT` entry, the common case; the report's block names):

| Part | Runtime calls | Work |
|---|---|---|
| `VU1Interpreter::run` + `beforeLoop` + `dispatch` | `fegetround` / `fesetround` twice, the registry walk, `canonical()` (about 150 ready cycles and about 50 queue slots scanned), `Ctx` set-up | per run, fixed |
| `runT<1>` prologue | `Ctx::book()`, `Ctx::cycle()` | per run |
| `E1528` + `L1140_1` (2 + 35 pairs) | none | straight-line |
| `L1258_*` vertex loop (27 pairs per pass; three copies, the flag-queue slots rotate) | **none** | about 3,800-3,950 instructions per pass |
| `L1330_*` epilogue (63 pairs, two XGKICKs) | `xgkickScan` x2, `xgkickStart` x2, `setCycle`, about 11 `xgkickCycles(n)` catch-ups before stores that commit while the first packet is in flight | about 5,460 instructions plus the copies |
| E end | `Ctx::flush()` = `flushPipelines`: per VU cycle `pipelinesPending` (about 50 slots), `commitReadyPipelines` (ER-104's hint skips it), `progressXgkick` | 2 cycles per qword of the vertex packet still to send |

**The vertex loop in the compiled object** (`dumpbin /disasm` of the current object; counts per pass of 27 pairs):

| Specialisation | Instructions | Calls (not inlined) | Stores | Loads | Stack references | Packed FP arithmetic |
|---|---|---|---|---|---|---|
| `L1258_0` | 3,950 | 70: `statusAfterFmac` 18, `reverseNibbles` 18, `normalizeOperand` 15, `lsuAddress` 8, `clipFlags` 3, `clipShift` 3, other 5 | 362 | 594 | 439 | 86 |
| `L1258_1` | 3,831 | 33: `normalizeOperand` 15, `reverseNibbles` 13, `clipFlags` 3, other 2 | 324 | 669 | 572 | 86 |
| `L1258_2` | 3,800 | 38: `reverseNibbles` 18, `normalizeOperand` 15, `clipFlags` 3, other 2 | 326 | 678 | 583 | 86 |
| `L1330_1` (epilogue) | 5,457 | 110: `reverseNibbles` 28, `statusAfterFmac` 26, `normalizeOperand` 22, `lsuAddress` 12, other 22 | 337 | 710 | 430 | 126 |

Over all of `runT<1>` (about 40,000 instructions): 687 calls, 1,210 `cvtps2pd`, 378 `unpcklpd` (most of them the
run-time rebuilding of double constants), 1,784 scalar `movss` to or from memory (lane-by-lane state copies). MSVC
inlined differently in each copy of the loop (`statusAfterFmac` and `lsuAddress` are calls in `L1258_0` only): the
inliner's budget runs out as the function grows. The pass does about 18 FMACs, 4 MAX / MINI, 2 FTOI, 3 CLIP, a DIV
and 27 lower ops; written out with the helpers inlined and the state in registers, that is about 1,700-2,000
instructions (a count from the helpers' bodies, **Unconfirmed**), so about half of the pass is overhead.

**ER-357's split, re-read with this:** "VU1 generated code" (7-11.5 ms) is the body above, prologue to E end,
including the helper calls; "VU1 pipeline flush" (0.4-0.8 ms) is the E end's per-cycle loop; the XGKICK path
(2.8-5.7 ms, `progressXgkick` 51% of it) was cut by ER-273 (-1.0 to -1.8 ms; the qword copy), but the per-cycle
calls remain.

### 11.2 The rule, and what may move to translation time

ER-259's rule stays: **every guest-visible result and every timing-dependent effect unchanged, and the bookkeeping
exact** (check mode compares every interpreter field; "bookkeeping only" differences count). What can be observed
of a VU1 run (section 4.1): the end state, VU1 data memory, the PATH1 packets (bytes and order), `vpu_stat`'s D / T
bits, and, for the next run or a bail-out, every scheduler field. Inside a run, the generated code hands control to
other code only:

1. at a **bail-out** (the interpreter's `runLoop` continues from the materialised state);
2. at the **run end** (`Ctx::flush`, then `run`'s tail, check mode's compare, the capture);
3. at **runtime calls during the run**: `xgkickScan` (reads VU1 data memory), `xgkickStart` (reads `m_cycle`),
   `xgkickCycles` (reads `m_xgkick`, VU1 data memory; at a packet's end `finishXgkick` hands the packet bytes to the
   GIF arbiter, the capture or check mode's sink / tap), `setCycle`.

Nothing in 3 reads a VU register, MAC, status, clip, Q, P, I, R or a bookkeeping field: `progressXgkick` /
`finishXgkick` read `m_xgkick` and data memory only, and the runtime's VU1 object (`PS2Runtime::m_vu1`) is touched
only by the `MSCAL` / `MSCNT` callbacks around a run (`ps2_runtime.cpp`, grep: `vu1()` has no caller, `m_vu1` no
other user). Section 10 marked the GIF side "read, not traced"; this grep narrows it, and check mode settles it.

So the strong invariant of section 5.1 ("`m_state` equals the interpreter's at **every pair boundary**") is more
than the rule needs. The tight path keeps a weaker, still exact one:

- **At every exit (a bail-out stub, the run end) the interpreter's whole state is exactly the interpreter's**:
  `m_state`, data memory, `m_cycle`, `m_xgkick`, every queue slot, every bookkeeping field.
- **At every runtime call during the run, data memory, `m_cycle` and `m_xgkick` are exact** (stores still commit to
  memory at their exact cycle; the XGKICK catch-up before each store stays).
- Between those points the generated code may hold any of it in locals.

The `--debug-bail` build turns every pair boundary into a possible exit, so it still proves the state at every pair
boundary, as ER-259 did.

What this lets the translator settle statically, by item:

| Per-cycle or per-pair work today | Known at translation time? | Tight path |
|---|---|---|
| VF / VI / ACC commits into `m_state` | Yes: the commit cycle and the lanes the entry still owns (the latest-write rule) are static | the commit becomes a register move between locals; `m_state` written at exits only |
| `s.mac` at every FMAC commit, `s.status` chain | Yes: which commits are overwritten before any read or exit | status kept in a local (the chain stays, in a register); MAC computed and written only where an exit or a flag read can see it |
| Bookkeeping per segment (ready cycles, latest marks, branch backup, last upper word, write sequence) | Yes, relative to the segment base (`cyc`, `seq`) | written at the loop's exits and in the stubs, with the offsets of the last write; not at every back-edge |
| Double constants (`FLT_MAX`, `FLT_MIN` as doubles, masks) | Yes: constants | bit-pattern constants (no FP operation, so `fenv_access` has nothing to forbid) |
| Helper calls | Yes: the op is fixed per site | force-inlined |
| XGKICK progress, one call per VU cycle | The cycle count is static between catch-ups; the bytes are run-time | one call per catch-up that loops over qwords |
| E-end flush, one `advanceOneCycle` per VU cycle | Yes: with only the XGKICK pending (the generator knows this statically for both programs) the end cycle follows from the packet size | one bulk copy, end cycle set exactly |
| Packet bytes, loop trip counts, the second XGKICK's wait | No (data) | unchanged: run time |

### 11.3 The steps

#### Step 1: bulk XGKICK cycles and a bulk run end (build card 1)

**What.** Two runtime changes inside `ps2_vu1_recomp.cpp` (the `vu1rc::Access` friend), behind a new switch
`PS2X_VU1_BULK` (unset or `1` = bulk after LuciDin's yes, unset = off until then; `0` = today's per-cycle calls;
`check` is not needed: `PS2X_VU1_RECOMP=check` already runs the interpreter as driver and the generated code with
the bulk calls as the shadow, and compares every field and packet). The generated code does not change: it already
calls `Ctx::xgkickCycles(n)` and `Ctx::flush()`.

- `Access::xgkickBulk(v, n)` (behind `Ctx::xgkickCycles`): the same result as n `progressXgkick` calls, one loop
  iteration per qword instead of one call per cycle. Exact because `progressXgkick` keeps `cycleCredit` at 0 or 1
  between calls (it starts at 1 at issue): the next qword needs `2 - cycleCredit` cycles; after the packet ends the
  remaining calls change nothing. Per qword it does exactly `progressXgkick`'s body: ER-273's one-wrap-test copy
  (or the byte copy when `PS2X_XGKICK_PATH=0`), the buffer-limit stop, the GIF tag parse through
  `vu1x::gifTagBytes`, `finishXgkick` at EOP, and `reportReservedInstruction` with the same codes at the same qword.
- `Access::finishBulk(v)` (behind `Ctx::flush`): if no queue slot is valid and no FDIV / EFU result is pending, the
  only thing `flushPipelines` would do is advance cycle by cycle until the transfer ends; so copy the rest (the loop
  above), add the cycles it took to `m_cycle`, set `m_state.cycles`, and set ER-104's hint exactly as the skipped
  `commitReadyPipelines` passes would have left it (`~0` if any of those cycles reached the hint, or always when
  ER-104's speed-ups are off; unchanged otherwise; the generated code writes `~0` after the flush anyway). Anything
  else pending: `flushPipelines` as today.
- **ER-273's member.** ER-273 wrote that a bulk member needs a new `VU1Interpreter` member in `ps2_vu1.h`, which
  `ps2_runtime.h` includes, so all 3,610 generated EE files would rebuild. It does not: `ps2_vu1.h` already declares
  `friend struct vu1rc::Access;` (ER-258), and `Access` is defined in `ps2_vu1_recomp.cpp`, so a new static member
  of `Access` reaches every private field with no header change. Only `ps2_vu1_recomp.cpp` (and the switch's
  reader) recompile; no step in this design touches `ps2_vu1.h`.
- The cost: `progressXgkick`'s per-qword body exists twice (the interpreter's and the bulk loop). Check mode and the
  replays catch a drift; the patch's header comment names the pair so a PS2Recomp update reviews both.
- **Measure in the same card (no change unless it pays):** the per-run fixed cost (the rounding-mode calls, the
  dispatch walk and `canonical()`'s scan; about 1,500-2,800 runs per frame at the dips). Build a trim only if the
  replay timing shows at least 0.15 ms per frame, as its own switch.

**Built by ER-377 (Tue 8 Dec 2026, patch 43, spike 55): measured -0.45 to -0.66 ms; the per-run trim not built.**

**Estimate (Unconfirmed):** -0.3 to -0.8 ms per frame at the dips (the flush's 0.4-0.8 ms mostly goes; the
epilogue's catch-ups get cheaper; ER-273's qword copy already took the copy cost itself). Offline: the replay passes
5-12% faster.

**Proof:** the 13 captures through `er139_vu1_replay` with `PS2X_VU1_BULK` 0 / 1, `PS2X_VU1_RECOMP` 1 and check
(0 differences, 0 mismatches, 0 bookkeeping-only; every run translated and ended), with `PS2X_XGKICK_PATH=check` and
`PS2X_SPEEDUPS=check` on (0 violations); `--budget` stops in check mode (a budget stop inside the transfer); a forced
bail-out run (bail-outs before and after the second XGKICK); mutated captures with a packet that the interpreter
stops on (the `er177_gs_diff mutate` pattern) in check mode; a live check run and a live A / B (ER-357's counters,
LuciDin drives, Hardware HF, GPU watchdog).

#### Step 2: the tight path, part 1: one more generated function, helpers inlined, constants folded (build card 2)

**What.**

- The generator emits a third function per program, `runTight` (Unofficial), beside `runT<false>` (ER-259's
  original path) and `runT<true>` (ER-260's fast paths), and `run()` picks it by a new switch `PS2X_VU1_TIGHT`
  (unset or `1` = the tight path after LuciDin's yes, unset = off until then; `0` = `runT<kFast>` as today, which
  `PS2X_VU1_FAST` still picks). `runT<false>` and `runT<true>` are emitted byte for byte as now (a `diff` of the
  generated files with the tight function removed).
- In card 2 `runTight`'s body is `runT<true>`'s, with two changes:
  - **every helper force-inlined.** Preferred: `[[msvc::forceinline_calls]]` on the call statements, so the
    helpers stay single (`vu1x` / `vu1f` as the interpreter and `runT` use them); the card first checks that MSVC
    14.41 accepts the attribute and honours it in a function this size (**Unconfirmed**; `[[msvc::flatten]]` on
    `runTight` is the other form to try). Fallback: a new header `src/lib/vu/ps2_vu1_tight.h` with `__forceinline`
    copies of the small integer helpers (`statusAfterFmac`, `statusAfterQ`, `lsuAddress`, `clipShift`, `clipFlags`,
    `fcand`, `viCommit`, ...) and of `vu1f`'s inner `reverseNibbles` / scalar `normalizeOperand`, each tested equal to
    the original exhaustively (all of them have domains of at most 2^32). `ps2_vu1_exact.h` and `ps2_vu1_fast.h`
    stay unchanged, so the interpreter and `runT` compile as before.
  - **double constants as bit patterns** (`_mm_castsi128_pd(_mm_set1_epi64x(...))` in place of a float constant
    converted at run time). Exact: the same value, and the conversion of a finite float to double is exact and
    raises no MXCSR flag, so dropping it changes no result and no host exception bit (ER-260 compares those).
  - Not `/Ob3` for the whole object library: it would change the code of `runT<false>` / `runT<true>` too; kept as a
    fallback only if the attributes fail, with the disassembly proof below then run on the old paths' behaviour
    (replays) instead.

**Built by ER-378 (Tue 8 Dec 2026, patch 44, spike 58):** with `[[msvc::flatten]]` (the attributes work); this step alone
1.03-1.05x in the replays, -0.6 to -1.0 ms per frame live. With two changes added on LuciDin's yes (16-byte register copies,
flags from one vector): 1.51-1.57x, **-2.8 to -3.9 ms**.

**Estimate (Unconfirmed):** 1.1-1.25x on the generated-code block (33-70 calls per pass and the constant rebuilds
go): -0.6 to -2.3 ms per frame at the dips.

**Proof:** ER-260's tests (R always, X with `ER260_EXHAUSTIVE=1`) extended to any copied helper (exhaustive
equality, MXCSR bits); the 13 captures with `PS2X_VU1_TIGHT` 0 / 1, `PS2X_VU1_RECOMP` 1 and check, `PS2X_VU1_FAST`
0 / 1 under `TIGHT=0` (the old paths unchanged); forced bail-outs (`--debug-bail`, 5 seeds); **disassembly identity**:
`dumpbin /disasm` of `runT<0>` and `runT<1>` before and after, compared with addresses, label numbers and
relocation targets normalised (shows the original and ER-260 paths compile to the same code); the disassembly of
`runTight` shows no call left except the runtime calls of 11.1; replay timing per capture; a live check run; a live
A / B.

#### Step 3: the tight path, part 2: state in locals, bookkeeping at the exits, MAC where it is read (build card 3)

**After ER-378 (Tue 8 Dec 2026):** the lane-by-lane copies and what they cost are gone already; the new estimate for the rest of this
step is 1.1-1.3x on the VU1 part, -0.6 to -1.7 ms per frame (Unconfirmed; spike 58.6).

**Built by ER-379 (Wed 9 Dec 2026, patch 47, spike 62)** as a fourth generated function, `runHomes` (switch `PS2X_VU1_HOMES`,
default on on LuciDin's yes), so `runTight` stays: the replays 1.22-1.26x faster than `runTight` (value homes 1.13-1.15x,
the carried bookkeeping about 7% more, MAC liveness 0-1%); the vertex loop 2,315-2,347 instructions per pass against
3,122-3,127; Worshipping Area's game thread -1.77 ms per frame (paired A / B). The by-value `vu1f` forms were not needed:
the homes are local arrays the flattened helpers read in place.

**What** (generator work in `gen.py`, `runTight` only):

- **Value homes.** At entry (canonical: nothing pending) the generator loads the guest state the program reads into
  locals: one `__m128` per VF register it uses, ACC, `int32_t` per VI, Q, P, I, R, MAC, status, clip, the working
  clip. Every commit becomes a local-to-local move (a partial-lane commit a mask merge, as `vu1f::storeDest` does);
  every operand read reads the local. The pending queue values stay in slot locals as now (a bail-out still fills
  the very same slots).
- **By-value helper forms.** `vu1f` gets forms taking and returning `__m128` (the same IEEE operations; today's
  pointer forms load and store around them). They live in the tight header so `ps2_vu1_fast.h` stays unchanged;
  tested equal to the pointer forms on ER-260's domains (exhaustive and random, MXCSR bits).
- **Write-back at the exits.** Each bail-out stub and the E end first store every local home to `m_state` (then the
  stub fills the queues and the bookkeeping as today). Data memory stores stay at their exact commit cycle (the
  XGKICK reads memory), and `cyc` / `m_cycle` stay exact at every runtime call.
- **Bookkeeping sunk to the exits.** The walk carries the bookkeeping not yet written as a static map (register,
  lane) -> (ready, sequence) relative to the segment base. At a loop head the map must be a fixed point, so the
  entries the loop never rewrites are written once on the loop's entry edge; the loop's own entries are written at
  its exit edges and in its stubs, with the last pass's offsets. The branch backup, last upper word and EFU resource
  the same way. In the vertex loop that removes about 100 stores per pass.
- **MAC liveness.** An FMAC's MAC word is needed only if its flag entry is still pending at an exit (materialised in
  the slot) or it is the last MAC committed before an exit or a flag read (`FM*`: none in these programs). Elsewhere
  `runTight` computes only the four status bits (straight from the lane masks: no nibble reversal) and the sticky
  bits. The status chain stays complete (sticky bits are an OR over every FMAC). A `vu1f` template flag (`kMac`)
  selects it; tested equal on the status bits.
- What does not change: the schedule, the static walk, the specialisations, the budget checks, the XGKICK pre-scan,
  catch-up and overlap rule, the slot layout, the E-end sequence, every refusal.

**Estimate (Unconfirmed):** 1.15-1.4x on what card 2 leaves (the lane-by-lane state copies, the store-forwarding
stalls, the reloads after VU data stores and the loop's bookkeeping stores go; MSVC still spills some of the 32 VF
homes, but to stack slots no `uint8_t *` store can alias): with card 2, 1.25-1.75x on the block, -1.4 to -4.9 ms per
frame at the dips.

**Proof:** as card 2, with more weight on the exits: forced bail-outs at random pair boundaries with at least 8
seeds over all 13 captures (every boundary of both programs hit, 0 differences); the `--budget` list of ER-259
(budget stops at every loop pass position) in check mode with **0 bookkeeping-only** results (the sunk bookkeeping);
the generator's report lists, per loop, the entries written on the entry edge and at the exits; the by-value forms'
tests; the disassembly shows the loop's stack references and `s.vf` lane stores gone (counts in the spike section);
a live check run over section 6.2's route; a live A / B at the dip spots; LuciDin's yes for default on.

#### What is not proposed

- Dropping or approximating any flag, bookkeeping field or cycle (section 9, Q9): every saving above is exact.
- AVX2 / SSE4.1 forms (`blendps`, `pshufb`, wider registers): the runtime builds for SSE2 (ER-145); a change of ISA
  level needs LuciDin's ruling and ER-145's proof first.
- LTCG for the cross-file calls: ER-254's card. After card 1 the generated code's remaining runtime calls are a
  few per run, so LTCG matters less here.
- Translating programs 0x0000 / 0x3000 (never seen run, Q2).

### 11.4 Estimates (all **Unconfirmed**; ms per frame of the game thread at ER-357's Hardware dip spots)

| Step | Attacks | Factor on its part | ms per frame |
|---|---|---|---|
| 1 Bulk XGKICK + bulk run end | flush 0.4-0.8, the epilogue's per-cycle catch-up calls | flush mostly gone | -0.3 to -0.8 |
| 2 Tight path: inlined helpers, folded constants | generated code 7-11.5 | 1.1-1.25x | -0.6 to -2.3 |
| 3 Tight path: state in locals, bookkeeping at the exits, MAC liveness | what step 2 leaves | 1.15-1.4x | -0.8 to -2.6 |
| Together | | 1.25-1.75x on the block | **-1.7 to -5.7** (planning figure about -3.5) |

What that would mean, with ER-273's measured own work (spike 51.3) and the other queued levers (ER-364 VIF1 -0.7 to
-1.5, ER-254 LTCG -0.8 to -2.5; all Unconfirmed): the dark first tunnels (16.2 ms), the waterfall view (13.6) and the
beach cliffs (11.4) land well under the about 14 ms a steady 60 needs; the tunnels (20.8 in spike 50; about 19.8
with ER-273's -1.0, an estimate: ER-273 did not stand there) reach about 10-16 (60 at the middle of the ranges); the waterfall close up (26.3 before ER-273) and the beach sea view
(14.2 own work, but the GS thread at 25 ms) still need ER-316 on the GS side. The enemy-dense spot by the brick
doorway (VU1 host 22 ms per frame, spike 51.3) gains most from steps 2-3, since its VU1 work per run doubled.

How each figure was reached: step 1 from ER-357's flush share; steps 2-3 from the instruction counts of 11.1 (about
half of each pass is overhead) with a discount because an out-of-order core hides part of it. Each card measures its
step offline (replay timing, quiet machine) and live (A / B) and reports before the next card starts: a go / no-go
point after each.

### 11.5 Proofs by card

| Proof | Card 1 | Card 2 | Card 3 |
|---|---|---|---|
| 13 VU1 captures (ER-257's 4, ER-259's 6, ER-270's 3), `PS2X_VU1_RECOMP` 1 and check, the new switch 0 / 1: 0 differences, 0 mismatches, 0 bookkeeping-only, every run translated | yes | yes | yes |
| The same with the old paths (`PS2X_VU1_FAST` 0 / 1 under the new switch 0) | yes | yes | yes |
| `PS2X_XGKICK_PATH=check`, `PS2X_SPEEDUPS=check`: 0 violations | yes | - | - |
| Forced bail-outs (`--debug-bail`), seeds x captures | 1 seed (around the XGKICKs) | 5 seeds | at least 8 seeds, every boundary hit |
| `--budget` stops in check mode | yes (inside the transfer) | yes | yes, every loop position; 0 bookkeeping-only |
| Mutated captures (a packet the interpreter stops on) | yes | - | - |
| ER-260's helper tests, R and X with MXCSR bits, extended to new helper forms | - | if copies are used | yes (by-value forms, `kMac`) |
| Disassembly identity of `runT<0>` / `runT<1>` (original paths kept) | - (generated code unchanged) | yes | yes |
| Replay timing per capture (5 passes, median) | yes | yes | yes |
| Live check run (Hardware HF, GPU watchdog; LuciDin drives; run tables) | yes | yes | yes, section 6.2's route |
| Live A / B at ER-357's dip spots (temporary counters, removed after) | yes | yes | yes |
| GS replay matrix | not needed: the GS replay feeds GS packets directly, runs none of this code, and the packets are compared byte for byte above | same | same |
| LuciDin's yes for default on | yes | yes | yes |

### 11.6 Build cards

One recomp card at a time (each touches `game_build`), after ER-364 frees the build slot. No card changes
`ps2_vu1.h`, so none rebuilds the 3,610 generated EE files: card 1 recompiles `ps2_vu1_recomp.cpp` (and the switch
reader), cards 2-3 the generated VU1 files and the replay tool. No fan-out: one generator, two programs.

| Order | Card | Model / effort | Files | Done when |
|---|---|---|---|---|
| 1 | **Bulk XGKICK cycles and a bulk run end** (this design's step 1, ER-273's member) | Opus, medium (Ultracode off) | `game_build` `src/lib/vu/ps2_vu1_recomp.cpp` (`Access::xgkickBulk`, `Access::finishBulk`, behind `Ctx::xgkickCycles` / `Ctx::flush`), a switch header (`PS2X_VU1_BULK`), `tools/er139_vu1_replay.cpp` (prints the switch); new patch + `patches/README.md` row; spike section | the proofs of 11.5's card 1 column; offline and live ms written down; the per-run fixed cost measured (trim only if at least 0.15 ms per frame, own switch); LuciDin's yes for default on |
| 2 | **The tight path, part 1** (step 2) | Opus, high (Ultracode off) | `tools/recomp/vu1recomp/gen.py`, `__main__.py` (the third function, the switch call), `tools/recomp/ER-139_vu1_recomp.md`; `game_build` the switch (`PS2X_VU1_TIGHT` in `ps2_vu1_recomp.h` / `.cpp`), `src/lib/vu/ps2_vu1_tight.h` if copies are needed, `ps2xTest/src/ps2_vu1_fast_tests.cpp` (copied helpers), the replay tool; new patch + README row; spike section | 11.5's card 2 column; `runTight` has no helper call left; old paths' disassembly identical; ms written down; LuciDin's yes |
| 3 | **The tight path, part 2** (step 3) | Opus, high (Ultracode off; xhigh only if a stub or bookkeeping difference resists a round) | `gen.py` (value homes, exit write-back, sunk bookkeeping, MAC liveness, report lines), `ps2_vu1_tight.h` (by-value `vu1f` forms, `kMac`), the tests; new patch + README row; spike section; this document (section 5.1's invariant: the tight path's form) | 11.5's card 3 column; the loop's per-pass instruction, call and stack counts written down against 11.1; ms written down; LuciDin's yes |

Cards 2 and 3 could be one card; they are split so card 2's measured gain (and whether MSVC's attributes work)
decides card 3's shape before the large generator change starts.

### 11.7 Risks, highest first

1. **A stub materialises a wrong value** (card 3: the value is in a local, the stub writes it back). Forced
   bail-outs at every boundary and check mode catch it at once; during development compare at every block
   boundary, as ER-259 did.
2. **Sunk bookkeeping off by a pass** (card 3): the budget-stop list puts stubs at every loop position; check mode's
   bookkeeping-only counter must stay 0 on every run.
3. **MSVC does not keep the locals in registers, or ignores the inlining attributes** (cards 2-3): the gain is
   short. Each card measures first (disassembly counts, replay timing) and reports a go / no-go; fallbacks are the
   copied `__forceinline` helpers and, last, splitting `runTight` into one function per block with the homes passed
   by reference (more calls: only if measured better).
4. **The bulk XGKICK loop drifts from `progressXgkick`** (card 1, a second copy of its per-qword body): check mode,
   the XGKICK check and the mutated captures; the patch names the pair for every PS2Recomp update.
5. **The compiler changes FP bits** (new helper forms, more inlining): the same IEEE operations under
   `fenv_access (on)`, `/fp:precise`, SSE2; ER-260's tests compare values and MXCSR bits; LTCG / AVX2 builds stay
   ER-254's (rerun the VU1 tests there before LTCG goes on).
6. **Code size and compile time**: a third function per program (about +40,000 instructions for 0x1000) and longer
   compiles of the generated files (**Unconfirmed**, about +50%); only one path runs, so the instruction cache sees
   one.
7. **The estimates miss**: they are judgements from instruction counts and ER-357's shares; each card's offline and
   live numbers correct them before the next card.

### 11.8 Questions for LuciDin

| # | Question | Settled by |
|---|---|---|
| Q11 | A third generated path (`runTight`) beside `runT<false>` / `runT<true>`, rather than changing `runT<true>` in place? (The design assumes yes: the as-shipped-first rule keeps every earlier path switchable.) | LuciDin; card 2 |
| Q12 | Default on for each new switch (`PS2X_VU1_BULK`, `PS2X_VU1_TIGHT`) after its proofs, as Q8 / ER-260 were? | LuciDin, per card |

### 11.9 Not verified / Unconfirmed / Unofficial

- **Not verified**: nothing was built or run; the disassembly is of program 0x1000 only (0x2000, about 7% of runs,
  has the same structure in the generator's report; its compiled code was not read); the object was the one in the
  build tree (compiled 29 Nov 23:09), and its match to the current generated source was checked by file times only.
- **Unconfirmed**: every factor and ms figure in 11.0, 11.3 and 11.4; that about half of each pass is overhead (the
  1,700-2,000 essential instructions are a count from the helpers' bodies, not a build); that MSVC 14.41 accepts and
  honours `[[msvc::forceinline_calls]]` / `[[msvc::flatten]]` in a function this size; the compile-time growth; that
  nothing reached from `finishXgkick` reads VU1 registers (a grep, settled by check mode).
- **Unofficial**: the tight path, `runTight`, `PS2X_VU1_TIGHT`, `PS2X_VU1_BULK`, `xgkickBulk`, `finishBulk`, value
  homes, `kMac`, and the block labels quoted from the generator's report.
