#!/usr/bin/env python3
"""ER-139 (design evidence, docs/vu1_recomp_design.md): disassemble the four VU1 microprograms of
SLUS_200.15 (the .vudata load copies named by .DVP.ovlytab) with the decoding of PS2Recomp's VU1Interpreter (game_build
ps2xRuntime/src/lib/vu/ps2_vu1_core.cpp decodeUpperUsage / decodeLowerUsage, ps2_vu1_upper.cpp execUpper,
ps2_vu1_lower.cpp execLower) and count what a static recompiler has to handle.

Output (game data: never commit it; ER-139 wrote it to C:/rs/recomp/work_er139/out): <out>/listing_<addr>.txt per
program, <out>/stats.txt.
Usage: python -I er139_vu_dump.py <SLUS_200.15> <out_dir>
"""
import collections
import hashlib
import struct
import sys
from pathlib import Path


def sections(elf):
    e_shoff, = struct.unpack_from("<I", elf, 0x20)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
    hdrs = [struct.unpack_from("<10I", elf, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    stroff = hdrs[e_shstrndx][4]
    for h in hdrs[1:]:
        o = stroff + h[0]
        yield elf[o:elf.index(b"\0", o)].decode("ascii"), h


UPPER = {}
for b, n in ((0, "ADD"), (4, "SUB"), (8, "MADD"), (0xC, "MSUB"), (0x10, "MAX"), (0x14, "MINI"), (0x18, "MUL")):
    for k in range(4):
        UPPER[b + k] = n + "xyzw"[k]
UPPER.update({0x1C: "MULq", 0x1D: "MAXi", 0x1E: "MULi", 0x1F: "MINIi", 0x20: "ADDq", 0x21: "MADDq",
              0x22: "ADDi", 0x23: "MADDi", 0x24: "SUBq", 0x25: "MSUBq", 0x26: "SUBi", 0x27: "MSUBi",
              0x28: "ADD", 0x29: "MADD", 0x2A: "MUL", 0x2B: "MAX", 0x2C: "SUB", 0x2D: "MSUB", 0x2E: "OPMSUB",
              0x2F: "MINI"})
USPECIAL = {}
for b, n in ((0, "ADDA"), (4, "SUBA"), (8, "MADDA"), (0xC, "MSUBA"), (0x18, "MULA")):
    for k in range(4):
        USPECIAL[b + k] = n + "xyzw"[k]
USPECIAL.update({0x10: "ITOF0", 0x11: "ITOF4", 0x12: "ITOF12", 0x13: "ITOF15", 0x14: "FTOI0", 0x15: "FTOI4",
                 0x16: "FTOI12", 0x17: "FTOI15", 0x1C: "MULAq", 0x1D: "ABS", 0x1E: "MULAi", 0x1F: "CLIP",
                 0x20: "ADDAq", 0x21: "MADDAq", 0x22: "ADDAi", 0x23: "MADDAi", 0x24: "SUBAq", 0x25: "MSUBAq",
                 0x26: "SUBAi", 0x27: "MSUBAi", 0x28: "ADDA", 0x29: "MADDA", 0x2A: "MULA", 0x2C: "SUBA",
                 0x2D: "MSUBA", 0x2E: "OPMULA", 0x2F: "NOP", 0x30: "NOP"})
LOWER = {0x00: "LQ", 0x01: "SQ", 0x04: "ILW", 0x05: "ISW", 0x08: "IADDIU", 0x09: "ISUBIU", 0x10: "FCEQ",
         0x11: "FCSET", 0x12: "FCAND", 0x13: "FCOR", 0x14: "FSEQ", 0x15: "FSSET", 0x16: "FSAND", 0x17: "FSOR",
         0x18: "FMEQ", 0x1A: "FMAND", 0x1B: "FMOR", 0x1C: "FCGET", 0x20: "B", 0x21: "BAL", 0x24: "JR",
         0x25: "JALR", 0x28: "IBEQ", 0x29: "IBNE", 0x2C: "IBLTZ", 0x2D: "IBGTZ", 0x2E: "IBLEZ", 0x2F: "IBGEZ"}
L40 = {0x30: "IADD", 0x31: "ISUB", 0x32: "IADDI", 0x34: "IAND", 0x35: "IOR"}
LSPECIAL = {0x30: "MOVE", 0x31: "MR32", 0x34: "LQI", 0x35: "SQI", 0x36: "LQD", 0x37: "SQD", 0x38: "DIV",
            0x39: "SQRT", 0x3A: "RSQRT", 0x3B: "WAITQ", 0x3C: "MTIR", 0x3D: "MFIR", 0x3E: "ILWR", 0x3F: "ISWR",
            0x40: "RNEXT", 0x41: "RGET", 0x42: "RINIT", 0x43: "RXOR", 0x64: "MFP", 0x68: "XTOP", 0x69: "XITOP",
            0x6C: "XGKICK", 0x70: "ESADD", 0x71: "ERSADD", 0x72: "ELENG", 0x73: "ERLENG", 0x74: "EATANxy",
            0x75: "EATANxz", 0x76: "ESUM", 0x77: "ERSQRT", 0x78: "ESQRT", 0x79: "ESIN", 0x7A: "ERCPR",
            0x7B: "WAITP", 0x7C: "EATAN", 0x7D: "EEXP"}
BRANCHES = {"B", "BAL", "JR", "JALR", "IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"}
COND = {"IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"}
FLAG_READ = {"FCEQ", "FCAND", "FCOR", "FCGET", "FSEQ", "FSAND", "FSOR", "FMEQ", "FMAND", "FMOR"}
FLAG_WRITE_L = {"FCSET", "FSSET"}
Q_UPPER = {"MULq", "ADDq", "MADDq", "SUBq", "MSUBq", "MULAq", "ADDAq", "MADDAq", "SUBAq", "MSUBAq"}
I_UPPER = {"MAXi", "MULi", "MINIi", "ADDi", "MADDi", "SUBi", "MSUBi", "MULAi", "ADDAi", "MADDAi", "SUBAi",
           "MSUBAi"}
NOFLAG_UPPER = {"MAX", "MINI", "MAXi", "MINIi", "ABS", "NOP", "CLIP"} | {f"MAX{c}" for c in "xyzw"} | \
    {f"MINI{c}" for c in "xyzw"} | {f"ITOF{n}" for n in (0, 4, 12, 15)} | {f"FTOI{n}" for n in (0, 4, 12, 15)}
FDIV = {"DIV", "SQRT", "RSQRT"}
EFU = {"ESADD", "ERSADD", "ELENG", "ERLENG", "EATANxy", "EATANxz", "ESUM", "ERSQRT", "ESQRT", "ESIN", "ERCPR",
       "EATAN", "EEXP"}
STORES = {"SQ", "ISW", "SQI", "SQD", "ISWR"}
DEST = lambda i: "".join(c for k, c in enumerate("xyzw") if (i >> (24 - k)) & 1)


def imm11(i):
    v = i & 0x7FF
    return v - 0x800 if v & 0x400 else v


def upper_name(u):
    op = u & 0x3F
    if op >= 0x3C:
        sp = (u & 3) | ((u >> 4) & 0x7C)
        return USPECIAL.get(sp, f"RESERVED_U{sp:02x}")
    return UPPER.get(op, f"RESERVED_U{op:02x}")


def lower_name(l):
    if l == 0 or l == 0x8000033C:
        return "NOP"
    hi = (l >> 25) & 0x7F
    if hi == 0x40:
        f = l & 0x3F
        if f in L40:
            return L40[f]
        if f >= 0x3C:
            f2 = (l & 3) | ((l >> 4) & 0x7C)
            return LSPECIAL.get(f2, f"RESERVED_L{f2:02x}")
        return f"RESERVED_L40_{f:02x}"
    return LOWER.get(hi, f"RESERVED_L{hi:02x}")


def fmt_upper(u):
    n = upper_name(u)
    d, ft, fs, fd = (u >> 21) & 0xF, (u >> 16) & 0x1F, (u >> 11) & 0x1F, (u >> 6) & 0x1F
    if n == "NOP":
        return "NOP"
    return f"{n}.{DEST(u)} vf{fd} vf{fs} vf{ft}"


def fmt_lower(l, pc, ibit):
    if ibit:
        return f"[I=0x{l:08X} {struct.unpack('<f', struct.pack('<I', l))[0]!r}]"
    n = lower_name(l)
    if n == "NOP":
        return "NOP"
    ft, fs, fd = (l >> 16) & 0x1F, (l >> 11) & 0x1F, (l >> 6) & 0x1F
    if n in ("B", "BAL", "IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"):
        tgt = (pc + 8 + imm11(l) * 8) & 0x3FFF
        return f"{n} vi{ft & 15} vi{fs & 15} -> 0x{tgt:04X}"
    return f"{n}.{DEST(l)} t={ft} s={fs} d={fd} imm={imm11(l)}"


def analyse(base, code):
    pairs = []
    for off in range(0, len(code), 8):
        l, u = struct.unpack_from("<II", code, off)
        pc = base + off
        ibit = bool(u & 0x80000000)
        pairs.append(dict(pc=pc, l=l, u=u, I=ibit, E=bool(u & 0x40000000), M=bool(u & 0x20000000),
                          D=bool(u & 0x10000000), T=bool(u & 0x08000000), un=upper_name(u),
                          ln="IMM" if ibit else lower_name(l)))
    return pairs


def main():
    elf = Path(sys.argv[1]).read_bytes()
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    stats = []
    # The .DVP.overlay sections in the file hold filler (0x72 / 0x00), not code. The code is the load copy in
    # .vudata named by .DVP.ovlytab (12-byte entries: strtab ref, load address, VU address); each copy is a
    # DMA packet whose VIFcode MPG (the word before the code: cmd 0x4A, NUM, IMM = VU address / 8) gives
    # the instruction count.
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    ph = struct.unpack_from("<8I", elf, phoff)
    rd = lambda a, n: elf[a - ph[2] + ph[1]:a - ph[2] + ph[1] + n]
    tab = [h for nm, h in sections(elf) if nm == ".DVP.ovlytab"][0]
    progs = []
    for k in range(tab[5] // 12):
        _ref, lma, vma = struct.unpack_from("<3I", elf, tab[4] + 12 * k)
        vif, = struct.unpack_from("<I", rd(lma - 4, 4))
        assert (vif >> 24) & 0x7F == 0x4A, hex(vif)
        num = (vif >> 16) & 0xFF or 256
        assert (vif & 0xFFFF) * 8 == vma, (hex(vif), hex(vma))
        progs.append((f"vudata 0x{lma:08X} (MPG NUM {num})", vma, rd(lma, num * 8)))
    for name, base, code in progs:
        pairs = analyse(base, code)
        by_pc = {p["pc"]: p for p in pairs}
        end = base + len(code)
        lst = []
        for p in pairs:
            bits = "".join(b if p[b] else "-" for b in "IEMDT")
            lst.append(f"{p['pc']:04X} {bits} {fmt_upper(p['u']):34s} | {fmt_lower(p['l'], p['pc'], p['I'])}")
        (out / f"listing_{base:04X}.txt").write_text("\n".join(lst) + "\n", encoding="utf-8", newline="\n")

        c_up = collections.Counter(p["un"] for p in pairs)
        c_lo = collections.Counter(p["ln"] for p in pairs)
        # leaders: program start, pair after each E-bit delay slot (MSCNT entry), branch targets, pair after a
        # branch's delay slot.
        leaders = {base}
        ebit_pcs = [p["pc"] for p in pairs if p["E"]]
        for pc in ebit_pcs:
            if pc + 16 < end:
                leaders.add(pc + 16)
        notes = []
        back_edges = 0
        for p in pairs:
            if p["ln"] in BRANCHES:
                if p["ln"] in ("JR", "JALR"):
                    notes.append(f"{p['pc']:04X} indirect {p['ln']}")
                else:
                    tgt = (p["pc"] + 8 + imm11(p["l"]) * 8) & 0x3FFF
                    leaders.add(tgt)
                    if tgt <= p["pc"]:
                        back_edges += 1
                    if not (base <= tgt < end):
                        notes.append(f"{p['pc']:04X} {p['ln']} target 0x{tgt:04X} outside this program")
                if p["pc"] + 16 < end:
                    leaders.add(p["pc"] + 16)
                ds = by_pc.get(p["pc"] + 8)
                if ds and ds["ln"] in BRANCHES:
                    notes.append(f"{p['pc']:04X} BRANCH IN DELAY SLOT ({ds['ln']})")
                if ds and ds["E"]:
                    notes.append(f"{p['pc']:04X} E bit in delay slot")
                if ds and ds["ln"] == "XGKICK":
                    notes.append(f"{p['pc']:04X} XGKICK in delay slot")
                # branch reading a VI written by the previous pair (interpreter: old value, readBranchVi)
                prev = by_pc.get(p["pc"] - 8)
                if prev and prev["ln"] in ("IADD", "ISUB", "IADDI", "IAND", "IOR", "IADDIU", "ISUBIU", "MTIR",
                                           "LQI", "LQD", "SQI", "SQD"):
                    notes.append(f"{p['pc']:04X} {p['ln']} right after {prev['ln']} (VI backup rule)")
            if p["E"]:
                ds = by_pc.get(p["pc"] + 8)
                notes.append(f"{p['pc']:04X} E bit; delay slot {ds['un'] if ds else '-'} | {ds['ln'] if ds else '-'}")
            if p["D"] or p["T"]:
                notes.append(f"{p['pc']:04X} D/T bit set")
            if p["ln"].startswith("RESERVED") or p["un"].startswith("RESERVED"):
                notes.append(f"{p['pc']:04X} reserved encoding {p['un']} | {p['ln']}")
        leaders = sorted(x for x in leaders if base <= x < end)
        # flag / Q / P read distance (pairs since the last writer, straight-line, no stall counted)
        dist = collections.Counter()
        last_fmac = last_clip = last_fdiv = last_efu = None
        for idx, p in enumerate(pairs):
            if p["pc"] in leaders and p["pc"] != base:
                pass
            ln, un = p["ln"], p["un"]
            if ln in FLAG_READ:
                src = last_clip if ln.startswith("FC") else last_fmac
                dist[(ln, "none" if src is None else min(idx - src, 9))] += 1
            if un in Q_UPPER:
                dist[("Q-read " + un, "none" if last_fdiv is None else min(idx - last_fdiv, 15))] += 1
            if ln == "MFP":
                dist[("MFP", "none" if last_efu is None else min(idx - last_efu, 60))] += 1
            if un not in NOFLAG_UPPER and not un.startswith("RESERVED"):
                last_fmac = idx
            if un == "CLIP" or ln == "FCSET":
                last_clip = idx
            if ln in FDIV:
                last_fdiv = idx
            if ln in EFU:
                last_efu = idx
        sha = hashlib.sha256(code).hexdigest()
        s = [f"== program at VU1 0x{base:04X}: {len(pairs)} pairs ({len(code)} bytes), section {name}, SHA-256 {sha}",
             f"   leaders (block starts) {len(leaders)}, backward branches {back_edges}, E bits {len(ebit_pcs)} at "
             + ", ".join(f"0x{x:04X}" for x in ebit_pcs),
             f"   I bits {sum(p['I'] for p in pairs)}, M bits {sum(p['M'] for p in pairs)}, "
             f"D {sum(p['D'] for p in pairs)}, T {sum(p['T'] for p in pairs)}",
             "   upper: " + ", ".join(f"{k} {v}" for k, v in sorted(c_up.items(), key=lambda kv: -kv[1])),
             "   lower: " + ", ".join(f"{k} {v}" for k, v in sorted(c_lo.items(), key=lambda kv: -kv[1])),
             "   read distances (pairs after last writer, straight-line order, 'none' = no writer before it):",
             "      " + ", ".join(f"{k[0]}@{k[1]} x{v}" for k, v in sorted(dist.items(), key=str)),
             "   notes:"] + ["      " + n for n in notes]
        stats.extend(s)
    (out / "stats.txt").write_text("\n".join(stats) + "\n", encoding="utf-8", newline="\n")
    print("\n".join(stats))


if __name__ == "__main__":
    main()
