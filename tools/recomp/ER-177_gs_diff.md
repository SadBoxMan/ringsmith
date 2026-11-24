# ER-177: comparing two GS captures (`er177_gs_diff.py`)

Written by ER-177 (Tue 24 Nov 2026). A host-side Python tool (standard library only) that reads two ER-142 GS
captures (`.er142gs`, format version 1, `ER-142_gs_capture.md`) and names where they first differ: a start-state
field, an op record (inside a GIF packet: the tag, loop, register and the A / B values of that qword), or a region of
GS local memory (address, GS page and block, A / B bytes). It is for ER-139's VU1 proofs (a frame captured with the
VU1 interpreter against the same frame with translated VU1: the PATH1 packets must be equal) and for any GS speed-up
whose capture should not change. It does not run the GS: it compares what two live runs recorded. To check that a
GS change keeps the pixels, replay one capture with `er142_gs_replay` (section 19 of `docs/recomp_spike.md`).

Findings and test runs: `docs/recomp_spike.md` section 21.

## Using it

Run with the decomp's venv (`..\Decomp\.venv\Scripts\python.exe -I tools\recomp\er177_gs_diff.py ...`) or any
Python 3.8+. A 9 MB capture reads in well under a second.

| Command | What it does |
|---|---|
| `info FILE [--ops N]` | Header, meta text, privileged registers, op counts per kind; self-checks: every GIF packet walks to its last byte, the stored end-VRAM SHA-256 matches the end local memory. `--ops N` lists the first N records. Exit 1 if a self-check fails |
| `diff A B [--ignore LIST] [--max N]` | Start state (layout fingerprint, start tick, MXCSR, the 20 privileged registers, the frontend and backend state blobs, start local memory), the op streams (paired record by record), end local memory. Prints the **first differing record** with its op index, kind and file offset in both files, then up to N further differing paired records and N differing VRAM regions |
| `summary A B [A2 B2 ...] [--dirs DIR_A DIR_B] [--frames] [--ignore LIST]` | One line per pair (IDENTICAL, or the first op difference, the number of differing paired records and differing end-VRAM bytes). `--dirs` pairs every `.er142gs` name found in both folders (for two builds capturing into two folders). `--frames` adds one line per game frame of a multi-frame capture |
| `mutate SRC DST --op N --byte K [--xor V]` / `mutate SRC DST --vram end\|start --addr X [--xor V]` | Writes a copy of SRC with one byte XORed (default V = 1): byte K of op record N's payload, or one byte of the start / end local memory. For testing the tool; the stored SHA-256 is left as it was (so `diff` warns about it). DST is game data like SRC: keep it on `E:` or in a scratch folder, never in git |

`--ignore` takes a comma list: `mxcsr` (drop Mxcsr records from both streams before pairing; the start MXCSR too),
`priv` (drop Priv records), `ticks` (ignore the header start tick, the privileged `vsyncTick` and the tick in each
Latch record: two live runs of the same frame start at different VBlank ticks), `start` (skip the state blobs and
start local memory), `vram` (skip end local memory). Exit status: 0 = no difference after `--ignore`, 1 = a
difference, 2 = a file or usage error (bad magic, other format version, truncated file).

### Reading a `diff`

```
Op stream: A 3284 records, B 3284 records (after --ignore); 1 paired records differ
  FIRST DIFFERENCE at paired record 2000 (frame 0): A op 2000 (GifPacket, file offset 0x4B334B), B op 2000 (...)
    first differing byte: packet offset 56 (qword 3)
    in: tag 0 loop 2 reg 0 (A+D CLAMP_1)
        B decodes it as: tag 0 loop 2 reg 0 (A+D XYOFFSET_1)
    A: lo=0x0000000000000000 hi=0x0000000000000008
    B: lo=0x0000000000000000 hi=0x0000000000000018
```

- "paired record" is the index after `--ignore` dropped records; "op" is the record's own index in its file
  (the index `er142_gs_replay` and `info --ops` use).
- Inside a GIF packet the tool walks the tags the way `GS::processGIFPacket` does (PACKED: NREG qwords per loop,
  descriptor 0x0E = A+D with the register in the high qword's low byte, 0x0F = NOP; REGLIST: 8-byte words, padded
  to a qword when NLOOP x NREG is odd; IMAGE and FLG=3: NLOOP qwords of data). Register names are `GSRegId` in
  `gs_types.h`. If the change is in the tag itself, both decodings and both raw qwords are printed; a change in
  bits the frontend does not read (tag bits 16-45, REGS nibbles past NREG) is called out.
- Other kinds print field by field (WriteRegister: register and value; Latch: tick, size, FBPs, pixel SHA-256;
  ConsumeLocalToHost: asked / returned bytes and their SHA-256; Priv: the seven registers; Mxcsr; ...).
- VRAM regions: runs of differing bytes, merged when less than 64 bytes apart; each gives the byte range, how many
  bytes differ, the GS page (8 KiB) and block (256 bytes), the word address (byte / 4) and the first 16 bytes on
  each side. Addresses are raw local-memory byte offsets (the CPU backend's linear 4 MiB), not swizzled x / y.

### Pairing and its limit

Records are paired by index. When one stream has an extra or a missing record, every record after it is paired
with the wrong one: the first difference is still exact (it names the first index where the streams part), but the
count of further differing records is then not meaningful, and the tool says so when the record counts differ.
Mxcsr records follow the host rounding mode in force at each GS call, and a translated VU1 may set it differently
from the interpreter (**Unconfirmed**: no translated build exists yet), so for interpreter-against-translated runs
start with `--ignore mxcsr,ticks` and look at MXCSR separately if the pixels differ.

## For ER-139 (interpreter against translated VU1)

1. Capture the same frame twice, once per build (`PS2X_GS_CAPTURE=<folder>`, a different folder per build). Two live
   runs do not reach the same frame state on their own: what makes the two runs reach the same frame is ER-139's
   (a deterministic input replay or the same `PS2X_GS_CAPTURE_AT` tick from a fixed start). Check the start state
   first: if `diff --ignore ticks` reports a start-state difference, the two captures are not of the same frame.
2. `diff A B --ignore mxcsr,ticks`. If the streams are equal, PATH1 sent the same bytes. If not, the first
   differing record names the packet and qword; a GIF packet's path is not recorded in format 1 (follow-up below),
   so whether that packet came from PATH1 (VU1 XGKICK) or PATH3 is not shown.

## Not covered (format 1 limits; possible capture-patch hook)

- The GIF path of each packet (PATH1 / PATH2 / PATH3) is not in the capture; all three record as `GifPacket`.
  A hook would be a format-2 record kind (for example `GifPacketPath`: u8 path, u32 size, data) written by the
  callers that know the path (the VU1 XGKICK handler, the GIF arbiter, PATH3 DMA) through a path argument or a
  thread-local set around the call. Designed only; not built (ER-177 does not touch `patches/`).
- No resynchronisation after an inserted or dropped record (pairing by index).
- No per-pixel x / y naming of VRAM regions (needs the PSM and buffer width of the region; the tool reports raw
  byte offsets).
