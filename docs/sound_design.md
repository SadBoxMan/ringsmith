# Sound for the PC port: what the game needs, and the options (ER-105)

Written by ER-105 (Opus 5.5, high), Mon 7 Dec 2026, from 14:53 Eastern. **Design only: nothing was built, run or
changed in the runtime.** Read: `C:\rs\recomp\game_build` (PS2Recomp e563698 plus the local patches, as it stood while
ER-377 was working in it), the decomp's C and assembly, the five sound modules on LuciDin's disc, and old run logs.
The module listings are game data and stay in `C:\rs\recomp\work_er105\`.

How each claim is marked:

- **[R]** read directly in code, data or a log.
- **[U]** Unconfirmed: a reading, an estimate or an inference that no run has tested.
- `func_...` names are addresses. What I say a function does is a reading, so **[U]** unless marked otherwise.
  SDK names (`sceSd...`, `sceHSyn_...`) come from the module's import number or the analyzer's database: **[U]** as
  names, **[R]** as calls.

Sizes: KB = 1,024 bytes.

## 0. Short answer

- **Why it is silent.** The PS2's sound chip (the SPU2) does not exist in the runtime. Its registers are a plain table
  of values and its DMA moves no data **[R]**. That alone silences everything. Behind it are four more faults, each of
  which would still silence one kind of sound (section 3).
- **`SPU:T/O` at boot is harmless.** It is the game's sound library saying "the chip did not finish its reset", because
  the runtime sets a status bit and never clears it.
- **Recommendation: emulate the SPU2 chip and let the game's own sound modules drive it** (option A). It is the only
  option that plays what the console played without rewriting Sony's and FromSoftware's drivers. The other options need
  the same chip emulation underneath and add work and risk on top.
- **The smallest audible step is movie sound.** Movies and voice lines are plain uncompressed 48 kHz stereo on the
  disc **[R]**. They need none of the chip's 48 voices, and the result can be proved sample by sample against the disc.
- **One fault reaches past sound.** The game cannot free IOP memory in the port, so every music bank after boot should
  fail to load **[U: arithmetic, not run]**. A scripted music change would then wait forever (section 3.3). It should
  be fixed first, with movie sound.

## 1. The pieces

The PS2 has a second processor, the IOP, which runs the sound. The game's main processor (EE) sends it commands by
remote procedure call (RPC) and data by DMA. The port runs the disc's real IOP modules in PS2Recomp's IOP interpreter.

| Module (`\IOP\`) | Role | RPC id | In the port |
|---|---|---|---|
| `LIBSD.IRX` | Sony's lowest sound library: writes SPU2 registers, starts sound DMA | none | loads and runs **[R]** |
| `MODMIDI.IRX` | Sony's MIDI sequencer (music) | none | loads; never ticks (3.2) |
| `MODHSYN.IRX` | Sony's synthesizer: turns notes into SPU2 voices | none | loads; never ticks (3.2) |
| `FSIOPSND.IRX` | FromSoftware's driver: music, effects, voice streaming. Symbols intact (`fsSndrFunc`, `adsProc`, ...) **[R]** | `0x1010` | loads, answers RPCs |
| `SDRDRV.IRX` | Sony's "remote libsd": lets the EE call LIBSD directly | `0x80000701` | loads; **never called**: the EE side is replaced by a stub (3.2, B6) |

## 2. The whole path, by kind of sound (part a)

All SPU2 offsets are from `0x1F900000`; the chip's second half ("core 1") is at `+0x400`. The register table was read
out of LIBSD itself **[R]**.

### 2.1 Music

| Step | What happens |
|---|---|
| Data | `ERDATA.BIN` entries `0x708`-`0x722`: 27 music banks. Each holds a header (HD, 1.4-3.3 KB), samples (BD, **526-729 KB**) and up to four sequences (57 in all) **[R]** |
| Load | `func_00164398` (in-game change, a state machine) or `func_00163840` (area start): ask for IOP memory (`func_001D3308`), copy there by DMA (`func_001CB918`), register the bank (RPC `0x1010`, command `0x1010`) |
| To the chip | command `0x90` -> `sceSdVoiceTrans` -> transfer address `0x1A8`, control `0x19A`, DMA channel 4 (`0x1F8010C0`) into the SPU2's own 2 MB. The EE then frees the IOP copy (`func_001CCAB0`) |
| Sequence | command `0x2000` -> `sceMidi_Load`; `0x2030` play, `0x2040` stop, `0x2050` / `0x2060` pause / resume, `0x1060` volume |
| Playing | an IOP hardware timer (horizontal-line clock, compare `0x42`: about 238 Hz) wakes the driver's `ATick` thread, which runs `sceMidi_ATick`, `sceHSyn_ATick`, `fsSnd_ATick` **[R]** |
| Notes | MODHSYN writes voice volume, pitch and envelope (`0x000`-`0x008` per voice), start / loop addresses (`0x1C0`...), key on `0x1A0`, key off `0x1A4`. Each tick it **reads back** the envelope level (`0x00A`) and the end flags (`0x340`) to see which voices are free **[R]** |
| Out | 24 ADPCM voices per core, then that core's reverb and mixer (`0x198`, `0x760`...); core 0 feeds core 1, core 1 feeds the speaker |

### 2.2 Sound effects

The effect banks load the same way: the system bank at boot (`func_001636A0`, `ERDATA` entry 2, BD 694 KB **[R]**) and
one per area (`func_00163790`). To play one, `func_001CD6B8` appends a small MIDI-like packet to a buffer. Once per
frame `func_001640C8` sends the buffer by DMA and calls command `0x1080` (`seFlush`). From there it is MODHSYN and the
voices, as for music, so effects also depend on the 238 Hz tick.

Reverb is on in normal play: `func_00163FC8` sets effect mode 4, depth `0x2700`, through command `0x40070` **[R]**.

### 2.3 Voice lines

| Step | What happens |
|---|---|
| Data | `\VOICE\VOICEALL.ADX` (468 MB): 472 streams with Sony's `SShd` / `SSbd` headers. Despite the name it is not CRI ADX. All are 16-bit stereo PCM, interleaved every 512 bytes; 471 say 48,000 Hz, one says 44,100 **[R]** |
| Start | the script command `func_001BE678` calls `func_00164890` -> `func_001CDE58` -> command `0x30C0` with a **disc sector number** and a 64 KB buffer |
| Streaming | FSIOPSND itself reads the disc (`sceCdRead`) on two IOP threads, then `sceSdBlockTrans` in loop mode: DMA channel 7 feeds the chip's direct PCM input ("AutoDMA", `0x1B0`) on core 1 |
| Script | polls command `0x30B0` until ready, then `0x3020` starts the sound; `0x3050` + `0x3030` stop and close |

The path sets no sample rate (the PCM input always runs at 48 kHz), so the 44,100 Hz stream plays about 9% fast on the
console too **[U]**. As shipped, it stays so.

### 2.4 Movies

All six `.PSS` files carry 48 kHz 16-bit stereo PCM in 512-byte blocks **[R]**. The player keeps a `0x6000`-byte ring
(128 ms) in IOP memory (`func_001C57C0`), fills it by DMA (`func_001C5B38`) and starts it with `func_001C5A60`. That
uses `sceSdRemote` (`func_001E28D0`, RPC `0x80000701`): `0x8010` sets volumes and mixers, `0x80E0` starts a looping
`sceSdBlockTrans` on core 0. While playing, the player asks `0x8100` how far the DMA has read and refills behind it.

After each in-game movie `func_00164760` closes the driver and starts it again from nothing, reloading the system
bank.

## 3. `SPU:T/O`, and where the path breaks today (part b)

### 3.1 `SPU:T/O`

LIBSD can print it in three places. Only the one in its chip reset can fire here **[U: by elimination, because the
runtime prints the text with its `%s` unfilled]**:

- The reset waits for the chip's status register (`0x344`) to read zero, gives up after 3,841 tries, prints, and goes on.
- The runtime sets status bit `0x80` whenever a sound DMA starts (`iop_memory.cpp`, `writeHardware32`) and nothing ever
  clears it, because it does not model the reset **[R]**.
- At boot the bit is still clear. The driver's own start-up then does one DMA, so **every later restart of the driver
  prints one line**. That fits the logs: 1 to 4 lines per run **[R]**, more in runs that pass more movies **[U]**.

It stops nothing. The `[%c%c%c%c] [%c%c%c%c]` lines after NEWGAME are not errors either: MODMIDI prints one for each
chunk it checks, good or bad **[R]**.

### 3.2 The breaks

| # | Break | Evidence | Silences |
|---|---|---|---|
| B1 | **No SPU2.** Its registers are entries in a hash table; nothing decodes, mixes or plays | `iop_memory.cpp` **[R]** | everything |
| B2 | **Sound DMA moves nothing.** It is marked done after two cycles per word. For streamed sound that is also about 384 times too fast (1 KB lasts 5.3 ms on the console, 14 microseconds here) | same **[R]** | everything |
| B3 | **The driver never ticks.** It installs its timer handler through `RegisterIntrHandler`; the runtime only fires timers set with `SetTimerHandler`. The handler also tests a "compare reached" bit (`0x800`) that the runtime never sets | `iop_timrman.cpp`, `iop_intrman.cpp`; `fsSnd_Init` **[R]** | music, effects |
| B4 | **IOP memory is never freed** (3.3) | **[R]** | music, area effects, effects after a movie |
| B5 | **Two disc maps.** The EE's file search hands out invented sectors from `0x100000` up; the IOP's disc reader has its own map, which ends well below that **[U: estimate]**. The voice read fails, and the driver retries until the runtime cuts it off at 2,000,000 instructions, on the game thread | `Support.h`, `iop_cdvd.cpp`; `adsSetWithLsn` **[R]** | voice lines (and probably a hitch per line **[U]**) |
| B6 | **`sceSdRemote` is a stub.** Volume commands are dropped and the play position is faked: 1,024 bytes further on each question | `Stubs/Audio.cpp` **[R]** | movies |
| B7 | **The host audio code is unreachable.** It waits for `VAGp` files or for calls on `0x80000701`; the game uses neither route, and the real SDRDRV owns that id | `ps2_audio.cpp`, `iop_subsystem.cpp` **[R]** | why `PS2X_AUDIO=1` changes nothing |

### 3.3 The memory fault (B4), because it may reach past sound

- The analyzer bound the SDK's IOP heap **init** and **alloc** to runtime stubs but not **free** (`func_001D3378`). The
  shipped free tests a "heap ready" flag that the shipped init sets. The stubbed init does not, so the flag keeps its
  -1 from the ELF and **free returns at once, reporting success** **[R]**.
- Even if free worked, the runtime's allocator only moves forward and never reuses a freed block **[R]**.
- The heap is 832 KB. The boot bank alone takes 714 KB of it **[R]**. Every music bank needs a block of at least
  526 KB, so **none should fit** **[U: arithmetic, not run]**.
- `func_00164398` reports "not finished" when it gets no memory, and its caller (`func_001BE4D8`, a script command)
  asks again every frame **[R]**. A script that changes the music would therefore never finish **[U]**. I did not chase
  this; see Q1.

### 3.4 Smaller faults to fix on the way

| # | Fault | Why it matters once sound works |
|---|---|---|
| B8 | An RPC from the EE runs its IOP function at once, even when a higher-priority IOP thread is part-way through **[R]** | on the console an RPC could never land in the middle of the driver's tick; it could corrupt the synthesizer's voice lists **[U]** |
| B9 | Sound-DMA interrupts ignore "interrupts off" (`CpuSuspendIntr`) **[R]** | the same kind of risk, smaller |
| B10 | Voice envelope and end flags read as 0 **[R]** | MODHSYN would take every voice for finished; goes away with B1 |

## 4. The options (part c)

| | A. Emulate the SPU2 under the game's modules | B. Replace LIBSD (HLE) | C. Replace the game's driver (HLE) |
|---|---|---|---|
| What we write | the chip: registers, DMA, 48 voices, reverb, mixer | the chip **and** LIBSD's 24 functions | the chip **and** FSIOPSND, MODHSYN, MODMIDI (about 16,600 instructions **[R]**) |
| Accuracy | best: every note, volume and tick comes from the shipped code | same chip; our LIBSD can differ | worst: a synthesizer and a sequencer rewritten from disassembly |
| Work **[U]** | 4-6 cards | A plus 1-2 cards | A plus many cards |
| CPU | the IOP interpreter runs the driver (section 5) | slightly less | least |
| Game data in git | none: the modules stay on the player's disc | Sony's reverb presets live in LIBSD's data, and we would need our own copy | the same problem, larger |
| Main risk | IOP timing (section 5.3) | hidden differences in DMA and interrupts | wrong notes and volumes that are hard to find |

**Why B and C save so little.** LIBSD is a thin layer: `sceSdSetParam` is one register write. And the voices are raw
PS2 ADPCM with the chip's own envelopes and reverb, so the chip has to be emulated whichever layer sits above it.

Upstream PS2Recomp has nothing to take: one commit since our base, not about sound (checked 7 Dec 2026 through
GitHub's API).

If the interpreter proves too slow, the modules can be translated to C++ ahead of time, as the VU1 programs were. That
keeps option A's accuracy. Not proposed now.

## 5. Cost and timing of option A

### 5.1 Cost per frame (budget 16.7 ms)

The IOP runs on the **game thread**, usually the limiting thread. It already costs 0.2-1.6 ms per frame (ER-357,
measured), much of it spent finding that no IOP thread has work.

| Part | Estimate per frame **[U]** | Basis |
|---|---|---|
| The driver's ticks in the interpreter | +0.2 to +1.2 ms | 4 ticks, guessed at 5,000-15,000 instructions each and 10-20 ns per instruction |
| SPU2 voices | +0.1 to +0.4 ms | 800 samples, 10-48 voices, 5-10 ns per voice-sample |
| Reverb, mixing, PCM input | +0.05 to +0.1 ms | |
| **IOP idle early-out** (nothing due before the target cycle: just move the clock) | **-0.2 to -1.0 ms** | removes part of the measured 0.2-1.6 ms with the same results |

So roughly -0.6 to +1.5 ms. The early-out should come before music.

### 5.2 Which thread

The chip's state stays with the IOP on the game thread. It is brought up to the present before any register access or
DMA, and at the end of each IOP slice. Results then do not depend on host timing, and replays can be bit-exact. Samples
go into a lock-free ring that the audio callback empties (raylib's, already linked).

If the voices cost too much, rendering can move to a worker fed by a time-stamped log of register writes. The envelopes
and end flags stay on the game thread, because the driver reads them back. The results would be the same.

### 5.3 Timing

- **Tempo and pitch are right by construction.** The IOP clock follows host time (ER-029) and 48,000 Hz is exactly one
  sample per 768 IOP cycles. Sound keeps its speed when the picture drops to 30 FPS.
- **Samples come in bursts**, because the IOP catches up once or twice per frame. The output needs about 60 ms of buffer
  **[U]**: less risks crackle at 24-30 FPS, more adds delay.
- **The sound card's clock differs slightly from the PC's.** Only the last output stage may stretch to hide that. The
  exact samples stay available for proofs.
- **Movies will pace themselves by real sound position** instead of B6's fake one. ER-335's freeze tests must be run
  again.
- **RPC order (B8):** before running an RPC, let higher-priority IOP threads finish, as the console would.

### 5.4 How it is proved

| Proof | Covers | Strength |
|---|---|---|
| **Against the disc:** record the port's samples and compare with the PCM on the disc times the volumes the game set | movies, voice lines | exact, no emulator needed |
| **SPU2 memory against the bank** after a load | bank upload, DMA | exact |
| **Known-answer tests:** ADPCM blocks, envelope curves, pitch steps, loop points, reverb impulse | voices, reverb | as good as the hardware documents |
| **Capture and replay:** log register writes and DMA with their sample time, replay offline to a WAV (like `er142_gs_replay`) | later changes and speed work | exact, port against itself |
| **PCSX2:** its save state (SPU2 memory and registers) and a recording at the same spot | music, effects | good, but PCSX2 is not the console |
| **LuciDin's ears** | everything | final |

## 6. Licences (part d)

The port is GPL-3.0. Checked 7 Dec 2026 in each project's own licence file through GitHub's API; no web page was
fetched. Compatibility is my reading, not legal advice.

| Source | Licence | May we copy it? |
|---|---|---|
| PCSX2's SPU2 (two files checked) | GPL-3.0+ | allowed by licence; **not planned** (default: no reuse, as Q9 in `gs_compute_design.md`) |
| DobieStation | GPL-3.0 | as PCSX2 |
| Play! | BSD-style | allowed by licence, keeping its notice; not planned |
| **ps2sdk** (its free libsd) | Academic Free License 2.0 | **No:** generally held incompatible with the GPL |
| **DuckStation** (today's code) | CC BY-NC-ND 4.0 | **No:** no derivatives, no commercial use |
| **Sony's SDK; the disc's modules and their tables** | proprietary | **No.** Run from the player's disc; never in git |
| miniaudio, raylib (host output) | public domain / MIT-0; zlib | yes; raylib is already linked |

The chip's behaviour (filter constants, envelope rates, reverb formula) is fact about hardware and may be written down
in our own code. Cards S4 and S5 need a hardware reference for it; see Q3.

## 7. Recommendation and build cards (part e)

**Status (ER-388, Wed 16 Dec 2026):** S5 is done as far as the game needs it (spike 81): music and effects go through the chip's reverb; the game sets one reverb
everywhere (mode 4, core 1, depth 0x2700), and spoken lines and movies stay dry, sample for sample. Of the rest it uses only one main volume sweep, which cannot be heard;
voice sweeps, noise, pitch modulation and the SPU2 interrupt are never asked for. `PS2X_SPU2_REVERB=0` gives the dry sound back. LuciDin's A / B against PCSX2 in Waterfall
Cavern is prepared (`work_er388\docs\ab_for_lucidin.md`), not yet run. Also: section 9's "whether the game uses noise, pitch modulation, volume sweeps or the SPU2
interrupt" is settled by spike 81.1.

**Status (ER-451, Tue 15 Dec 2026):** the sound chip runs in every run; muted means silent at the speaker only (no audio device). A muted run no longer stops about 100 ms at
each spoken line and is 0.26 ms a frame cheaper (spike 80). `PS2X_SPU2_MUTED=0` brings back the old muted runs.

**Status (ER-385, Tue 15 Dec 2026):** S2 is done (spike 78): the characters speak; all 472 lines of the disc play exactly, and a line no longer stops the game for 100 ms.
B5 is gone, with three faults behind it (thread stacks, read time, heap size). Only with the sound chip: a muted run still loses about 100 ms per line (the cure: the chip in every run, muted at the speaker: LuciDin chose it as a card of its own, Tue 15 Dec 2026).

**Status (ER-387, Mon 14 Dec 2026):** S4 is done (spike 76): music and effects are heard, LuciDin calls them right; B10 is gone. The title screen is silent on the PS2 too
(LuciDin). Next: S2 (spoken lines) and S5 (reverb); their hand-over is `ER-387_for_S2_ER-385_and_S5_ER-388.md` in the dispatcher's notes folder.

**Status (ER-386, Sun 13 Dec 2026):** S1 is done (spike 67), S3 is done (spike 70: B3, B8, B9; the chip's memory; the capture). What S3 corrected here: the title
screen asks for no music (Unconfirmed against the console; LuciDin is being asked), so "title music" below means an area's music; the early-out saves more than the driver costs (5.1); a script's
change of music works (3.3); LIBSD does write through register `0x1AC` at its start. S4's hand-over: spike 70.4.

**Option A, in this order.** Every card needs the build slot, so one at a time. Each also adds its patch to `patches/`,
a section to `docs/recomp_spike.md`, and a switch back to the old behaviour. S1 comes first; S2 and S3 can swap.

| Card | Work | Main files | Done when | Model |
|---|---|---|---|---|
| **S1. Movie sound** (first audible step) | a minimal SPU2: real register file, sample clock, status and reset, PCM input with real DMA pacing on both cores, mixer, host output, WAV recording. Un-stub `sceSdRemote` (`func_001E2788`, `_2850`, `_28D0`). **Fix B4:** bind `func_001D3378` to the free stub; make the allocator reuse blocks | new `ps2xIOP/src/emulator/core/iop_spu2.*`; `iop_memory.*`, `iop_emulator.cpp`, `ps2_runtime.cpp`; `tools/recomp/make_configs.py` and the regenerated functions | LuciDin hears the Agetec logo and the opening movie in sync; the recording equals the disc's PCM times the game's volumes; ER-335's movie tests pass; a music bank's memory request succeeds | Opus, high |
| **S2. Voice lines** | one disc map for EE and IOP (B5); RPC order (B8) | `iop_cdvd.cpp`, `ps2_iop_host.cpp`, `iop_rpc.cpp` | the NEWGAME cutscene speaks; a recorded line equals the disc's; no hitch at a line's start | Opus, high |
| **S3. The driver runs** (still silent) | timer interrupts (B3), interrupt masking (B9), DMA into 2 MB of SPU2 memory, the idle early-out, register capture. No sound yet, on purpose: B10 must wait for S4, so the proof is the upload and the tick rate | `iop_timrman.cpp`, `iop_intrman.cpp`, `iop_emulator.cpp`, `iop_spu2.*` | SPU2 memory equals the bank byte for byte; about 238 ticks per second; IOP cost measured before and after | Opus, high |
| **S4. Music and effects** | the 48 voices: ADPCM, pitch and interpolation, envelopes, loops, key on / off, end flags; the replay tool | `iop_spu2.*`, `ps2xIOP/tests`, a replay tool | title music and footsteps play; known-answer tests pass; a capture replays identically twice; cost measured | Opus, high (xhigh if a voice fault resists) |
| **S5. Reverb and the rest** | both reverbs, noise, pitch modulation, volume sweeps, the SPU2 interrupt | `iop_spu2.*`, tests | reverb tests pass; LuciDin's A / B against PCSX2 in a cave | Opus, high |
| **S6. Check and finish** | PCSX2 comparison, buffer and speed tuning, mute / volume settings for the launcher (ER-345) | output code, docs | 60 FPS spots stay at 60; no crackle in a 10-minute run; LuciDin signs off | Opus, medium |

S1 is the largest first step that can still be proved exactly. If it needs splitting, B4 alone is a small, silent card
(Opus, medium) and could go first.

## 8. Questions for LuciDin

| # | Question | Recommendation |
|---|---|---|
| Q1 | **In the port, have you seen a scene or event that never finishes, or music-related scenes that get stuck?** B4 predicts it for scripted music changes | an answer tells us whether to fix B4 ahead of sound |
| Q2 | Code reuse: PCSX2's SPU2 code may legally be copied. Write our own? | **our own, no copying**, as for the renderer |
| Q3 | S4 and S5 need a public description of the chip. May the card fetch one (after checking the site's robots and terms), or will you save the pages? | the card checks first, then asks you if it is refused |
| Q4 | Can you record sound from a real PS2? | useful, not required; otherwise PCSX2 recordings |
| Q5 | Sound on by default once it works? Today every run is muted unless `PS2X_AUDIO=1` | **on for players after S4**; our test runs stay muted unless you ask |

## 9. Not verified

- **Nothing was run.** Every break is read from code, and only their combined effect (silence) has been observed.
- That no music bank loads today, that a script can hang on it, and the hitch per voice line (3.2, 3.3).
- Which of LIBSD's three messages `SPU:T/O` is (3.1).
- All costs in section 5.1, and the 60 ms buffer.
- The exact tick rate: 15,734 / 66 = 238.4 Hz by the runtime's timer rule; the real timer may count one line more.
- Whether the game uses noise, pitch modulation, volume sweeps or the SPU2 interrupt. S5 covers them in any case.
- The roles given to `func_...` and the meaning of the driver's commands beyond what the calls show.
- The size of each area's effect bank (those are inside the map files).
- The "one commit upstream" check covers PS2Recomp's default branch only, not its open pull requests.
