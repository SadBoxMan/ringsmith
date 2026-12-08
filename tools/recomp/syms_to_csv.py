# ER-008: write a PS2Recomp "Ghidra map" CSV (name,start,end,size; end exclusive)
# from the FUNC symbols of our split's symbol ELF. Output stays outside the repo.
#
# ER-074: also take the code blocks the split labels as data. spimdisasm writes a whole function as a `dlabel`
# block (an STT_OBJECT symbol, still named func_XXXXXXXX) when one of its words decodes as an invalid
# instruction (docs/toolchain.md 6.1: func_001D73D0, func_001D7658, func_001DECA0, each a VU0 `vsqrt` with a
# stray field, or a constant that doubles as a no-op). Left out, PS2Recomp emits no body for them and every call
# ends at `[guest-branch:missing-target]` (NEWGAME: JAL 0x001D73D0 from 0x00123CAC). Only OBJECT symbols with a size,
# in an executable section, named func_* or at one of those three addresses (ER-404: whatever they are called), are taken.
# ER-074: every row is written with its address name (func_XXXXXXXX), not the split's current name. At ER-008
# all names were address names; since then the decomp has named some (sqrtf, dpadd, ...). PS2Recomp only avoids
# C++ keywords, so a generated function called `sqrtf` could clash with the C runtime, and each rename would
# rename generated files. The recomp output thus depends only on the function boundaries.
#
# ER-404: the map must stay the one the game was generated from (docs/recomp_spike.md sections 56 and 57). If it comes out
# different the script says so, writes nothing and exits 1; --accept-changes writes it anyway, for a change that has
# been looked at (then update EXPECTED_* here).
# Usage: python -I syms_to_csv.py <syms.elf> <out.csv> [--accept-changes]
import hashlib, struct, sys
EXPECTED_COUNT = 3609
EXPECTED_SHA1 = 'c53d8c32e9933168486f48558bbaaacd24476ef6'  # of the whole CSV
DATA_LABELLED = (0x001D73D0, 0x001D7658, 0x001DECA0)
# Functions the decomp has split off since, joined to the one before them again: {start: the row it belongs to}. The
# recompiled code does not need the split (the game's row already has an entry at 0x001D8220).
# Split off, 0x001D8220 would also wake the analyzer's binding sceCdInitEeCB@0x001D8220, which has no effect inside a
# longer row: the runtime's version would replace the shipped code.
JOIN = {0x001D8220: 0x001D8148}
# ER-408: rows that keep the end they have in the game's map: {start: end}. The decomp has func_001D73D0 in C since
# ER-407, so its symbol stops before the pad word (`nop`) at 0x001D7404. Only an end at, or one such word past, the
# symbol's own is taken, and never one that reaches into the next row.
ENDS = {0x001D73D0: 0x001D7408}
args = [a for a in sys.argv[1:] if a != '--accept-changes']
accept = len(args) != len(sys.argv) - 1
src, dst = args
d = open(src, 'rb').read()
assert d[:4] == b'\x7fELF' and d[4] == 1 and d[5] == 1
shoff, = struct.unpack_from('<I', d, 0x20)
shentsize, shnum = struct.unpack_from('<HH', d, 0x2E)
secs = [struct.unpack_from('<IIIIIIIIII', d, shoff + i * shentsize) for i in range(shnum)]
SHF_EXECINSTR = 0x4
rows, data_blocks = [], []
for s in secs:
    if s[1] != 2:  # SHT_SYMTAB
        continue
    strtab = secs[s[6]]
    for off in range(s[4], s[4] + s[5], 16):
        name_off, value, size, info, other, shndx = struct.unpack_from('<IIIBBH', d, off)
        kind = info & 0xF
        if size == 0 or kind not in (1, 2):  # STT_OBJECT / STT_FUNC with a size
            continue
        so = strtab[4] + name_off
        name = d[so:d.index(b'\0', so)].decode()
        if kind == 1:
            if not (name.startswith('func_') or value in DATA_LABELLED) or shndx >= len(secs) or not secs[shndx][2] & SHF_EXECINSTR:
                continue
            data_blocks.append(name)
        rows.append((value, name, size))
rows.sort()
for (v1, n1, s1), (v2, n2, s2) in zip(rows, rows[1:]):
    assert v1 + s1 <= v2, f'overlap: {n1} and {n2}'
joined = []
for v, n, sz in rows:
    if v in JOIN and joined and joined[-1][0] == JOIN[v]:
        v1, n1, _ = joined[-1]
        joined[-1] = (v1, n1, v + sz - v1)
        print(f'joined 0x{v:08X} ({n}) to 0x{v1:08X}')
    else:
        joined.append((v, n, sz))
rows = joined
for i, (v, n, sz) in enumerate(rows):
    if v not in ENDS:
        continue
    end = ENDS[v]
    if end - (v + sz) not in (0, 4):
        sys.exit(f'ERROR: 0x{v:08X} ({n}) ends at 0x{v+sz:08X}, ENDS says 0x{end:08X}; nothing written')
    if i + 1 < len(rows) and end > rows[i + 1][0]:
        sys.exit(f'ERROR: ENDS: 0x{v:08X} ({n}) to 0x{end:08X} reaches into 0x{rows[i+1][0]:08X}; nothing written')
    if end != v + sz:
        print(f'0x{v:08X} ({n}) ends at 0x{end:08X}, not 0x{v+sz:08X}')
    rows[i] = (v, n, end - v)
text = 'name,start,end,size\n' + ''.join(f'func_{v:08X},0x{v:08X},0x{v+sz:08X},{sz}\n' for v, n, sz in rows)
sha1 = hashlib.sha1(text.encode()).hexdigest()
print(len(rows), 'functions, of which', len(data_blocks), 'data-labelled code blocks:', ', '.join(sorted(data_blocks)))
have = {v for v, n, sz in rows}
missing = [f'0x{v:08X}' for v in DATA_LABELLED if v not in have]
if missing:
    sys.exit(f'ERROR: no function at {", ".join(missing)} (see DATA_LABELLED); nothing written')
if len(rows) != EXPECTED_COUNT or sha1 != EXPECTED_SHA1:
    what = f'ERROR: THE FUNCTION MAP HAS CHANGED: {len(rows)} functions (expected {EXPECTED_COUNT}), SHA-1 {sha1}'
    if not accept:
        sys.exit(what + '; nothing written (look at what changed, then --accept-changes)')
    print(what.replace('ERROR', 'WARNING') + '; written anyway (--accept-changes)')
with open(dst, 'w', newline='\n') as f:
    f.write(text)
