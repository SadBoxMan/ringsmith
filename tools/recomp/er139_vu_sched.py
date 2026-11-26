#!/usr/bin/env python3
"""ER-139 (design evidence, docs/vu1_recomp_design.md 4.2): static timing walk of the four VU1 programs with the
interpreter's own scheduling rules, to see what a static recompiler can resolve at translation time.

Transcribed from game_build ps2xRuntime/src/lib/vu/ps2_vu1_core.cpp: decodeUpperUsage, decodeLowerUsage,
decodeInstructionPair (upperVfShadowReg / suppressedLowerVf), calculatePairReadyCycle, markPairWrites, run
(queue latencies; flags +4, Q 7 / 13, P per EFU op, m_efuResourceReady = issue + latency - 1, ACC +1).
Abstract state = remaining cycles of every pending item, relative to the pair boundary. XGKICK transfer
length is data: the second XGKICK's stall is reported as dynamic.

Usage: python -I er139_vu_sched.py <SLUS_200.15>   (prints the walk; the output is game data: never commit it)
"""
import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import er139_vu_dump as D  # noqa: E402

LANE = lambda c: 1 << (3 - c)
FMAC_LAT = 4


class Usage:
    __slots__ = ("vfr", "vfw", "vir", "viw", "accr", "accw", "lat", "vflat", "vilat", "pipe", "waitq", "waitp",
                 "readsclip", "delaysbr", "reserved", "name")

    def __init__(self):
        self.vfr = {}
        self.vfw = (0, 0)
        self.vir = 0
        self.viw = 0
        self.accr = 0
        self.accw = 0
        self.lat = 0
        self.vflat = 0
        self.vilat = 0
        self.pipe = None
        self.waitq = self.waitp = self.readsclip = self.delaysbr = self.reserved = False
        self.name = ""

    def r(self, reg, lanes):
        if lanes:
            self.vfr[reg] = self.vfr.get(reg, 0) | lanes

    def w(self, reg, lanes):
        if reg and lanes:
            if self.vfw[0] == 0:
                self.vfw = (reg, lanes)
            elif self.vfw[0] == reg:
                self.vfw = (reg, self.vfw[1] | lanes)


def upper_usage(u):
    s = Usage()
    s.pipe, s.lat, s.name = "fmac", FMAC_LAT, D.upper_name(u)
    op, dest = u & 0x3F, (u >> 21) & 0xF
    fs, ft, fd = (u >> 11) & 0x1F, (u >> 16) & 0x1F, (u >> 6) & 0x1F
    if op <= 0x2F:
        s.r(fs, dest)
        s.w(fd, dest)
        if op <= 0x1B:
            s.r(ft, LANE(op & 3))
        elif op >= 0x28:
            s.r(ft, 0xE if op == 0x2E else dest)
        if op in (8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2D, 0x2E):
            s.accr = dest
        return s
    if op >= 0x3C:
        sp = (u & 3) | ((u >> 4) & 0x7C)
        wa = sp <= 0xF or 0x18 <= sp <= 0x1C or sp == 0x1E or 0x20 <= sp <= 0x2A or 0x2C <= sp <= 0x2E
        if wa:
            s.r(fs, dest)
            if sp <= 0x1B:
                s.r(ft, LANE(sp & 3))
            elif 0x28 <= sp <= 0x2E:
                s.r(ft, 0xE if sp == 0x2E else dest)
            s.accw = dest
            if 8 <= sp <= 0xF or sp in (0x21, 0x23, 0x25, 0x27, 0x29, 0x2D):
                s.accr = dest
        elif 0x10 <= sp <= 0x17 or sp == 0x1D:
            s.r(fs, dest)
            s.w(ft, dest)
        elif sp == 0x1F:
            s.r(fs, 0xE)
            s.r(ft, 0x1)
        elif sp not in (0x2F, 0x30):
            s.reserved = True
        return s
    s.reserved = True
    return s


def lower_usage(l):
    s = Usage()
    s.name = D.lower_name(l)
    if l == 0 or l == 0x8000033C:
        return s
    hi = (l >> 25) & 0x7F
    vt, vs = (l >> 16) & 0x1F, (l >> 11) & 0x1F
    it, is_, id_ = (l >> 16) & 0xF, (l >> 11) & 0xF, (l >> 6) & 0xF
    dest = (l >> 21) & 0xF

    def rvi(r):
        if r:
            s.vir |= 1 << r

    def wvi(r):
        if r:
            s.viw |= 1 << r

    def setp(p, lat):
        s.pipe, s.lat = p, lat

    if hi == 0x00:
        setp("lsu", 4); rvi(is_); s.w(vt, dest)
    elif hi == 0x01:
        setp("lsu", 1); rvi(it); s.r(vs, dest)
    elif hi == 0x04:
        setp("lsu", 4); rvi(is_); wvi(it)
    elif hi == 0x05:
        setp("lsu", 1); rvi(is_); rvi(it)
    elif hi in (0x08, 0x09):
        setp("ialu", 1); s.delaysbr = True; rvi(is_); wvi(it)
    elif hi in (0x10, 0x12, 0x13):
        setp("ialu", 1); s.readsclip = True; wvi(1)
    elif hi == 0x11:
        setp("fmac", FMAC_LAT)
    elif hi in (0x14, 0x16, 0x17):
        setp("ialu", 1); wvi(it)
    elif hi == 0x15:
        setp("fmac", FMAC_LAT)
    elif hi in (0x18, 0x1A, 0x1B):
        setp("ialu", 1); rvi(is_); wvi(it)
    elif hi == 0x1C:
        setp("ialu", 1); s.readsclip = True; wvi(it)
    elif hi == 0x20:
        setp("branch", 0)
    elif hi == 0x21:
        setp("branch", 1); wvi(it)
    elif hi == 0x24:
        setp("branch", 0); rvi(is_)
    elif hi == 0x25:
        setp("branch", 1); rvi(is_); wvi(it)
    elif hi in (0x28, 0x29):
        setp("branch", 0); rvi(is_); rvi(it)
    elif hi in (0x2C, 0x2D, 0x2E, 0x2F):
        setp("branch", 0); rvi(is_)
    elif hi == 0x40:
        f = l & 0x3F
        if f in (0x30, 0x31, 0x34, 0x35):
            setp("ialu", 1); s.delaysbr = True; rvi(is_); rvi(it); wvi(id_)
        elif f == 0x32:
            setp("ialu", 1); s.delaysbr = True; rvi(is_); wvi(it)
        elif f < 0x3C:
            s.reserved = True
        else:
            sp = (l & 3) | ((l >> 4) & 0x7C)
            comp = LANE((l >> 21) & 3)
            if sp in (0x30, 0x31):
                setp("fmac", 4); s.r(vs, 0xF if sp == 0x31 else dest); s.w(vt, dest)
            elif sp in (0x34, 0x36):
                setp("lsu", 4); s.vilat = 1; s.delaysbr = True; rvi(is_); wvi(is_); s.w(vt, dest)
            elif sp in (0x35, 0x37):
                setp("lsu", 1); s.delaysbr = True; rvi(it); wvi(it); s.r(vs, dest)
            elif sp == 0x38:
                setp("fdiv", 7); s.r(vs, comp); s.r(vt, LANE((l >> 23) & 3))
            elif sp == 0x39:
                setp("fdiv", 7); s.r(vt, LANE((l >> 23) & 3))
            elif sp == 0x3A:
                setp("fdiv", 13); s.r(vs, comp); s.r(vt, LANE((l >> 23) & 3))
            elif sp == 0x3B:
                s.pipe = "fdiv"; s.waitq = True
            elif sp == 0x3C:
                setp("ialu", 1); s.delaysbr = True; s.r(vs, comp); wvi(it)
            elif sp == 0x3D:
                setp("fmac", 4); rvi(is_); s.w(vt, dest)
            elif sp == 0x3E:
                setp("lsu", 4); rvi(is_); wvi(it)
            elif sp == 0x3F:
                setp("lsu", 1); rvi(is_); rvi(it)
            elif sp in (0x40, 0x41):
                setp("fmac", 4); s.w(vt, dest)
            elif sp in (0x42, 0x43):
                setp("ialu", 1); s.r(vs, comp)
            elif sp == 0x64:
                setp("fmac", 4); s.w(vt, dest)
            elif sp in (0x68, 0x69):
                setp("ialu", 1); wvi(it)
            elif sp == 0x6C:
                setp("xgkick", 2); rvi(is_)
            elif 0x70 <= sp <= 0x7D and sp != 0x7B:
                lat = {0x70: 11, 0x71: 18, 0x72: 18, 0x77: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x7C: 54, 0x76: 12,
                       0x78: 12, 0x7A: 12, 0x79: 29, 0x7D: 44}[sp]
                setp("efu", lat)
                if 0x70 <= sp <= 0x73:
                    s.r(vs, 0xE)
                elif sp == 0x74:
                    s.r(vs, 0xC)
                elif sp == 0x75:
                    s.r(vs, 0xA)
                elif sp == 0x76:
                    s.r(vs, 0xF)
                else:
                    s.r(vs, comp)
            elif sp == 0x7B:
                s.pipe = "efu"; s.waitp = True
            else:
                s.reserved = True
    else:
        s.reserved = True
    return s


NOFLAG = D.NOFLAG_UPPER


class State:
    """Remaining cycles of each pending item at a pair boundary (top of the run loop)."""

    def __init__(self):
        self.vf = {}      # (reg, comp) -> remaining
        self.vi = {}      # reg -> remaining
        self.acc = {}
        self.flags = []   # (remaining, kind)
        self.fdiv = 0
        self.efu = []
        self.efures = 0
        self.backup = 0   # VI reg whose old value a branch in the next pair reads (0 = none)
        self.xg = "none"  # none / active

    def key(self):
        return (tuple(sorted(self.vf.items())), tuple(sorted(self.vi.items())), tuple(sorted(self.acc.items())),
                tuple(sorted(self.flags)), self.fdiv, tuple(sorted(self.efu)), self.efures, self.backup, self.xg)

    def copy(self):
        n = State()
        n.vf, n.vi, n.acc, n.flags = dict(self.vf), dict(self.vi), dict(self.acc), list(self.flags)
        n.fdiv, n.efu, n.efures, n.backup, n.xg = self.fdiv, list(self.efu), self.efures, self.backup, self.xg
        return n

    def advance(self, n):
        if n <= 0:
            return
        dec = lambda d: {k: v - n for k, v in d.items() if v - n > 0}
        self.vf, self.vi, self.acc = dec(self.vf), dec(self.vi), dec(self.acc)
        self.flags = [(r - n, k) for r, k in self.flags if r - n > 0]
        self.fdiv = max(0, self.fdiv - n)
        self.efu = [r - n for r in self.efu if r - n > 0]
        self.efures = max(0, self.efures - n)

    def empty(self):
        return not (self.vf or self.vi or self.acc or self.flags or self.fdiv or self.efu or self.efures)


def step(p, st, ev):
    """One pair: returns (stall cycles, dynamic?) and mutates st to the next pair boundary."""
    up = upper_usage(p["u"])
    lo = Usage() if p["I"] else lower_usage(p["l"])
    ready = 0
    for us in (up, lo):
        for reg, lanes in us.vfr.items():
            for c in range(4):
                if lanes & LANE(c):
                    ready = max(ready, st.vf.get((reg, c), 0))
        for r in range(1, 16):
            if us.vir & (1 << r):
                ready = max(ready, st.vi.get(r, 0))
        for c in range(4):
            if us.accr & LANE(c):
                ready = max(ready, st.acc.get(c, 0))
    if lo.pipe == "fdiv" and st.fdiv:
        ready = max(ready, st.fdiv)
    if lo.pipe == "efu":
        ready = max(ready, st.efures)
    if lo.waitq and st.fdiv:
        ready = max(ready, st.fdiv)
    if lo.waitp and st.efu:
        ready = max(ready, max(st.efu))
    dynamic = lo.pipe == "xgkick" and st.xg == "active"
    st.advance(ready)
    # reads of not-yet-committed results (the interpreter gives the old value: no stall for these)
    ln, un = lo.name, up.name
    if ln in D.FLAG_READ:
        kinds = ("clip", "fcset") if ln.startswith("FC") else ("fmac", "fsset")
        if any(k in kinds for _r, k in st.flags):
            ev["stale " + ln] += 1
        else:
            ev["fresh " + ln] += 1
    if un in D.Q_UPPER:
        ev[("stale " if st.fdiv else "fresh ") + "Q read"] += 1
    if ln == "MFP":
        ev[("stale " if st.efu else "fresh ") + "P read (MFP)"] += 1
    if ln in D.BRANCHES and st.backup and (lo.vir & (1 << st.backup)):
        ev["branch reads old VI (backup rule)"] += 1
    # issue
    if un not in NOFLAG and not up.reserved and ((p["u"] >> 21) & 0xF):
        st.flags.append((FMAC_LAT, "fmac"))
    if un == "CLIP":
        st.flags.append((FMAC_LAT, "clip"))
    if ln == "FCSET":
        st.flags.append((FMAC_LAT, "fcset"))
    if ln == "FSSET":
        st.flags.append((FMAC_LAT, "fsset"))
    # same-pair shadow rule (decodeInstructionPair)
    if up.vfw[0] and (up.vfw[0] in lo.vfr or lo.vfw[0] == up.vfw[0]):
        ev["upper/lower same-register pair (shadow rule)"] += 1
    for us, isupper in ((lo, False), (up, True)):
        reg, lanes = us.vfw
        if reg and not (not isupper and up.vfw[0] == reg and lo.vfw[0] == reg):
            lat = us.vflat or us.lat
            for c in range(4):
                if lanes & LANE(c):
                    st.vf[(reg, c)] = lat
    for r in range(1, 16):
        if lo.viw & (1 << r):
            st.vi[r] = lo.vilat or lo.lat
    for c in range(4):
        if up.accw & LANE(c):
            st.acc[c] = 1
    if lo.pipe == "fdiv" and not lo.waitq:
        st.fdiv = lo.lat
    if lo.pipe == "efu" and not lo.waitp:
        st.efu.append(lo.lat)
        st.efures = lo.lat - 1
    st.backup = 0
    if lo.delaysbr and lo.viw:
        st.backup = next(r for r in range(1, 16) if lo.viw & (1 << r))
    if lo.pipe == "xgkick":
        st.xg = "active"
        ev["XGKICK"] += 1
    st.advance(1)
    return ready, dynamic


def walk(base, pairs):
    by_pc = {p["pc"]: p for p in pairs}
    end = base + 8 * len(pairs)
    ebit = [p["pc"] for p in pairs if p["E"]]
    entries = [("MSCAL", base)] + [("MSCNT", pc + 16) for pc in ebit if pc + 16 < end]
    out = []
    seen = {}
    work = [(kind, pc, State(), kind) for kind, pc in entries]
    blocks = collections.defaultdict(set)
    ev_total = collections.Counter()
    while work:
        kind, pc, st, path = work.pop()
        k = (pc, st.key())
        if k in seen:
            continue
        seen[k] = True
        blocks[pc].add(st.key())
        cyc = stalls = 0
        dyn = []
        ev = collections.Counter()
        cur = pc
        while True:
            p = by_pc[cur]
            s, dynamic = step(p, st, ev)
            cyc += s + 1
            stalls += s
            if dynamic:
                dyn.append(cur)
            br = p["ln"] if not p["I"] else ""
            if br in D.BRANCHES or p["E"]:
                ds = by_pc[cur + 8]
                s2, d2 = step(ds, st, ev)
                cyc += s2 + 1
                stalls += s2
                if d2:
                    dyn.append(cur + 8)
                if p["E"]:
                    succ = []
                else:
                    tgt = (cur + 8 + D.imm11(p["l"]) * 8) & 0x3FFF
                    succ = [tgt] + ([cur + 16] if br in D.COND else [])
                break
            cur += 8
        ev_total.update(ev)
        out.append((pc, path, cyc, stalls, dyn, st.empty(), succ, dict(ev)))
        for s_pc in succ:
            if len(blocks[s_pc]) < 8:
                work.append((kind, s_pc, st.copy(), path + f">{s_pc:04X}"))
    return out, blocks, ev_total


def main():
    elf = Path(sys.argv[1]).read_bytes()
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    ph = struct.unpack_from("<8I", elf, phoff)
    rd = lambda a, n: elf[a - ph[2] + ph[1]:a - ph[2] + ph[1] + n]
    tab = [h for nm, h in D.sections(elf) if nm == ".DVP.ovlytab"][0]
    for k in range(tab[5] // 12):
        _r, lma, vma = struct.unpack_from("<3I", elf, tab[4] + 12 * k)
        vif, = struct.unpack_from("<I", rd(lma - 4, 4))
        num = (vif >> 16) & 0xFF or 256
        pairs = D.analyse(vma, rd(lma, num * 8))
        out, blocks, ev = walk(vma, pairs)
        print(f"== program 0x{vma:04X}: {len(out)} (block, entry state) specialisations over {len(blocks)} block "
              f"starts: " + ", ".join(f"0x{b:04X} x{len(s)}" for b, s in sorted(blocks.items())))
        for pc, path, cyc, stalls, dyn, empty, succ, e in sorted(out):
            print(f"   block 0x{pc:04X} via {path[:40]:40s} cycles {cyc:3d} (stall {stalls:2d})"
                  f"{' DYNAMIC stall at ' + ','.join(f'0x{x:04X}' for x in dyn) if dyn else ''}"
                  f" exit-state {'empty' if empty else 'pending'} -> {','.join(f'0x{s:04X}' for s in succ) or 'END'}")
        print("   events: " + ", ".join(f"{k} x{v}" for k, v in sorted(ev.items())))


if __name__ == "__main__":
    main()
