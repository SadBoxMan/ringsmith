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
