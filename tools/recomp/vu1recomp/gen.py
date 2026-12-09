"""The VU1 generator (ER-259): one C++ function per VU1 microprogram, equal to the interpreter at every pair boundary.

How it works (design: Recomp docs/vu1_recomp_design.md sections 4 and 5; runtime API: tools/recomp/ER-139_vu1_recomp_rt.md):

- The walk replays VU1Interpreter::runLoop (ps2_vu1_core.cpp) at translation time, one pair at a time, from each
  entry over every branch outcome, keyed by (block start, scheduler state). The scheduler state is the interpreter's
  own: every queue entry in its slot (first free slot, freed at commit), its ready / issue cycle and write sequence
  relative to the block start, which lanes it still owns (the latest-write rule), the ready cycles that can still
  stall a read, the EFU resource, the old-VI branch backup and whether an XGKICK may be in flight. Values are run-time
  C++ locals indexed by the slot, so a slot layout is a static fact and a bail-out can fill the very same slots.
- Each pair is emitted as: the commits due at its loop-top cycle (already done by the previous pair's advance), the
  commits of its stall cycles, the upper op, the lower op (both reading the committed registers, as the interpreter's
  same-pair shadow rule makes them), the queue writes in runLoop's order (upper VF, lower VF, ACC, VI), the ready
  cycles (markPairWrites), the old-VI backup, then the advance to the next cycle (its commits in
  commitReadyPipelines' order: flags, FDIV, EFU, stores, VF, VI, ACC).
- Only XGKICK transfers and loop trip counts are run-time. The transfer runs through the interpreter's own
  progressXgkick (Ctx::xgkickCycles), caught up before every store that commits while a packet may be in flight, so
  PATH1 sees exactly the interpreter's memory at every cycle. A pre-scan of the packet's GIF tags at the XGKICK
  boundary gives its size (so the finish cycle and the second XGKICK's wait are known) and refuses a packet the
  interpreter would stop on (bail-out before the XGKICK). A store into a packet still in flight bails out at the next
  boundary.
- The scheduler bookkeeping (ready cycles, latest-write marks, write sequence, working clip, last upper word, old-VI
  backup, EFU resource, ER-104's commit hint) is kept exact: written once per segment exit for the lanes the segment
  wrote. So check mode and the replays compare every interpreter field (none relaxed).
- A bail-out (budget, malformed packet, store into a packet in flight, a block past the specialisation cap, the
  debug option) fills the interpreter's queues slot by slot (Ctx::put*), writes the bookkeeping and returns
  Exit::Bailout at a pair boundary; runLoop finishes the run.
- ER-260: the function is a template, runT<kFast>; at each FMAC (non-crossed), MAX / MINI and FTOI site the fast path
  (vu1f, ps2_vu1_fast.h) sits under `if constexpr (kFast)` and ER-259's text, unchanged, under the `else`, so
  runT<false> is the original path; run() picks one per run by vu1rc::fastPaths() (PS2X_VU1_FAST).
- ER-378: a third path, the function runTight, is runT<true>'s text (the fast path alone at each site) with every helper
  inlined (VU1T_FLATTEN), four helpers from ps2_vu1_tight.h and registers copied 16 bytes at a time; run() picks it by
  vu1rc::tightPath() (PS2X_VU1_TIGHT).
- ER-379: a fourth path, the function runHomes, from a walk of its own (Gen(sink=True)), picked over runTight by
  vu1rc::homesPath() (PS2X_VU1_HOMES): the guest registers in locals written back at the exits (tight_lines, value
  homes), the scheduler bookkeeping carried in the walk's state (St.bk) to the exits instead of written at every block
  end, and MAC computed only where it can be read (MAC liveness; vu1t::fmac's kMac). runT and runTight are emitted as
  before, byte for byte.

Names (vu1gen, segment, stub, runT, kFast, ...) are Unofficial.
"""

import re

import decode as D

QSIZE = {"flag": 8, "efu": 2, "store": 8, "vf": 16, "vi": 8, "acc": 8}
CAP_STATES = 8
# ER-260: the FMAC forms and operand sources with a fast path in ps2_vu1_fast.h (the crossed OPMSUB / OPMULA forms
# keep only the phase-1 helper).
FAST_FORMS = ("Add", "Sub", "Mul", "Madd", "Msub")
FAST_SRCS = ("Bc", "Q", "I", "Vec")
# ER-378: the helpers runTight takes from ps2_vu1_tight.h (copies equal in every bit); it inlines every other one.
TIGHT_HELPERS = (("vu1f::fmac<", "vu1t::fmac<"), ("vu1f::ftoi<", "vu1t::ftoi<"), ("vu1x::divValue(", "vu1t::divValue("),
                 ("vu1x::eleng(", "vu1t::eleng("))
DATA_SIZE = 0x4000
LANES = range(4)


class Refuse(Exception):
    pass


class Alt(str):
    """ER-378: an emitted line that runTight writes differently: .tight is its text there, None to leave it out."""

    def __new__(cls, text, tight=None):
        line = super().__new__(cls, text)
        line.tight = tight
        return line


class TightOnly(str):
    """ER-379: an emitted line that only runTight has (runT leaves it out); its text may be a marker for tight_lines."""


# ER-379: the guest registers runTight keeps in locals (value homes): VU1State field -> local name.
HOME_FIELDS = (("acc", "hacc"), ("q", "hq"), ("p", "hp"), ("i", "hi"), ("r", "hr"), ("mac", "hmac"), ("clip", "hclip"),
               ("status", "hstatus"))
WRITE_BACK = "@ER379_WRITE_BACK@"


def cname(c):
    return "xyzw"[c]


def mask_lanes(mask):
    return [c for c in LANES if mask & D.lane(c)]


def mask_str(mask):
    return "".join(cname(c) for c in mask_lanes(mask)) or "-"


# ----------------------------------------------------------------------------------------------------------------
# Upper / lower op classification (execUpper / execLower)
# ----------------------------------------------------------------------------------------------------------------

def fmac_kind(upper):
    """vu1x::fmacKindOf: (form, src, bc) or None."""
    op = upper & 0x3F
    special = op >= 0x3C
    code = D.upper_special(upper) if special else op
    if code <= 0x03:
        return ("Add", "Bc", code & 3)
    if code <= 0x07:
        return ("Sub", "Bc", code & 3)
    if code <= 0x0B:
        return ("Madd", "Bc", code & 3)
    if code <= 0x0F:
        return ("Msub", "Bc", code & 3)
    if 0x18 <= code <= 0x1B:
        return ("Mul", "Bc", code & 3)
    table = {0x1C: ("Mul", "Q"), 0x1E: ("Mul", "I"), 0x20: ("Add", "Q"), 0x21: ("Madd", "Q"), 0x22: ("Add", "I"),
             0x23: ("Madd", "I"), 0x24: ("Sub", "Q"), 0x25: ("Msub", "Q"), 0x26: ("Sub", "I"), 0x27: ("Msub", "I"),
             0x28: ("Add", "Vec"), 0x29: ("Madd", "Vec"), 0x2A: ("Mul", "Vec"), 0x2C: ("Sub", "Vec"),
             0x2D: ("Msub", "Vec")}
    if code in table:
        f, s = table[code]
        return (f, s, 0)
    if code == 0x2E:
        return ("OpMula" if special else "OpMsub", "Cross", 0)
    return None


def upper_desc(u):
    op = u & 0x3F
    if op >= 0x3C:
        sp = D.upper_special(u)
        names = {0x10: "ITOF0", 0x11: "ITOF4", 0x12: "ITOF12", 0x13: "ITOF15", 0x14: "FTOI0", 0x15: "FTOI4",
                 0x16: "FTOI12", 0x17: "FTOI15", 0x1D: "ABS", 0x1F: "CLIP", 0x2F: "NOP", 0x30: "NOP"}
        k = fmac_kind(u)
        if k:
            return "%s%s.ACC" % (k[0], k[1])
        return names.get(sp, "U?%02X" % sp)
    k = fmac_kind(u)
    if k:
        return "%s%s" % (k[0], k[1] + ("xyzw"[k[2]] if k[1] == "Bc" else ""))
    return {0x10: "MAXx", 0x11: "MAXy", 0x12: "MAXz", 0x13: "MAXw", 0x14: "MINIx", 0x15: "MINIy", 0x16: "MINIz",
            0x17: "MINIw", 0x1D: "MAXi", 0x1F: "MINIi", 0x2B: "MAX", 0x2F: "MINI"}.get(op, "U?%02X" % op)


LOWER_HI = {0x00: "LQ", 0x01: "SQ", 0x04: "ILW", 0x05: "ISW", 0x08: "IADDIU", 0x09: "ISUBIU", 0x10: "FCEQ",
            0x11: "FCSET", 0x12: "FCAND", 0x13: "FCOR", 0x14: "FSEQ", 0x15: "FSSET", 0x16: "FSAND", 0x17: "FSOR",
            0x18: "FMEQ", 0x1A: "FMAND", 0x1B: "FMOR", 0x1C: "FCGET", 0x20: "B", 0x21: "BAL", 0x24: "JR", 0x25: "JALR",
            0x28: "IBEQ", 0x29: "IBNE", 0x2C: "IBLTZ", 0x2D: "IBGTZ", 0x2E: "IBLEZ", 0x2F: "IBGEZ"}
LOWER_40 = {0x30: "IADD", 0x31: "ISUB", 0x32: "IADDI", 0x34: "IAND", 0x35: "IOR"}
LOWER_SP = {0x30: "MOVE", 0x31: "MR32", 0x34: "LQI", 0x35: "SQI", 0x36: "LQD", 0x37: "SQD", 0x38: "DIV", 0x39: "SQRT",
            0x3A: "RSQRT", 0x3B: "WAITQ", 0x3C: "MTIR", 0x3D: "MFIR", 0x3E: "ILWR", 0x3F: "ISWR", 0x40: "RNEXT",
            0x41: "RGET", 0x42: "RINIT", 0x43: "RXOR", 0x64: "MFP", 0x68: "XTOP", 0x69: "XITOP", 0x6C: "XGKICK",
            0x70: "ESADD", 0x71: "ERSADD", 0x72: "ELENG", 0x73: "ERLENG", 0x74: "EATANxy", 0x75: "EATANxz",
            0x76: "ESUM", 0x77: "ERSQRT", 0x78: "ESQRT", 0x79: "ESIN", 0x7A: "ERCPR", 0x7B: "WAITP", 0x7C: "EATAN",
            0x7D: "EEXP"}
COND_BRANCH = {"IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"}
EFU_FN = {"ESADD": "esadd", "ERSADD": "ersadd", "ELENG": "eleng", "ERLENG": "erleng", "ESUM": "esum",
          "ERSQRT": "ersqrt", "ESQRT": "esqrt", "ESIN": "esin", "ERCPR": "ercpr", "EATAN": "eatan", "EEXP": "eexp",
          "EATANxy": "eatanPair", "EATANxz": "eatanPair"}


def lower_name(l, ibit):
    if ibit:
        return "IMM"
    if l == 0 or l == 0x8000033C:
        return "NOP"
    hi = (l >> 25) & 0x7F
    if hi == 0x40:
        f = l & 0x3F
        if f in LOWER_40:
            return LOWER_40[f]
        if f >= 0x3C:
            return LOWER_SP.get(D.lower_special(l), "L?")
        return "L?"
    return LOWER_HI.get(hi, "L?")


def imm15(l):
    v = (l & 0x7FF) | ((l >> 10) & 0x7800)
    return v - 0x10000 if v & 0x8000 else v


def imm5(l):
    v = (l >> 6) & 0x1F
    return v - 32 if v & 0x10 else v


def imm12(l):
    return (((l >> 21) & 1) << 11) | (l & 0x7FF)


def normalize_operand_bits(bits):
    e = (bits >> 23) & 0xFF
    if e == 0:
        return bits & 0x80000000
    if e == 0xFF:
        return (bits & 0x80000000) | 0x7F7FFFFF
    return bits


# ----------------------------------------------------------------------------------------------------------------
# Scheduler state
# ----------------------------------------------------------------------------------------------------------------

class Ent:
    """A pending queue entry. Times are relative to the current segment's base cycle, sequences to its base
    sequence (the k-th write of the segment has sequence k)."""

    __slots__ = ("kind", "slot", "ready", "issue", "seq", "reg", "mask", "live", "fk", "wm", "ws", "wst", "wc",
                 "fsst", "src", "mid")

    def __init__(self, kind, slot, ready, src):
        self.kind, self.slot, self.ready, self.src = kind, slot, ready, src
        self.issue = self.seq = None
        self.reg = self.mask = 0
        self.live = 0
        self.fk = None
        self.wm = self.ws = self.wst = self.wc = False
        self.fsst = 0
        self.mid = None  # ER-379: runTight's MAC id of an FMAC flag entry (None: the MAC is always computed)

    def clone(self):
        n = Ent(self.kind, self.slot, self.ready, self.src)
        for a in ("issue", "seq", "reg", "mask", "live", "fk", "wm", "ws", "wst", "wc", "fsst", "mid"):
            setattr(n, a, getattr(self, a))
        return n

    def key(self):
        return (self.kind, self.slot, self.ready, self.issue, self.seq, self.reg, self.mask, self.live, self.fk,
                self.wm, self.ws, self.wst, self.wc, self.fsst)


class St:
    def __init__(self):
        self.q = {k: [None] * n for k, n in QSIZE.items()}
        self.fdiv = None
        self.vfr = {}     # (reg, comp) -> ready cycle that can still stall a read
        self.vir = {}     # reg -> ready
        self.accr = {}    # comp -> ready
        self.efures = None
        self.backup = 0   # VI reg of a valid old-VI backup at this boundary (0 = none)
        self.xgk = False  # an XGKICK may be in flight
        # ER-379 (runTight's walk only, Gen(sink=True)): the bookkeeping the blocks before have not written yet, relative
        # to this base: ("vf", reg, comp) / ("vi", reg) / ("acc", comp) -> (ready, seq); "backup" -> the VI reg of the
        # old-VI backup record (its value is still in bbv); "upper" -> the last upper word.
        self.bk = {}

    def clone(self):
        n = St()
        n.q = {k: [e.clone() if e else None for e in v] for k, v in self.q.items()}
        n.fdiv = self.fdiv.clone() if self.fdiv else None
        n.vfr, n.vir, n.accr = dict(self.vfr), dict(self.vir), dict(self.accr)
        n.efures, n.backup, n.xgk = self.efures, self.backup, self.xgk
        n.bk = dict(self.bk)
        return n

    def entries(self):
        for k in ("flag", "efu", "store", "vf", "vi", "acc"):
            for e in self.q[k]:
                if e:
                    yield e
        if self.fdiv:
            yield self.fdiv

    def key(self):
        ents = tuple(sorted(e.key() for e in self.entries()))
        return (ents, tuple(sorted(self.vfr.items())), tuple(sorted(self.vir.items())), tuple(sorted(self.accr.items())),
                self.efures, self.backup, self.xgk, tuple(sorted(self.bk.items(), key=repr)))

    def nothing_pending(self, t):
        if any(True for _ in self.entries()):
            return False
        if any(r > t for r in self.vfr.values()) or any(r > t for r in self.vir.values()) or \
                any(r > t for r in self.accr.values()):
            return False
        return self.efures is None or self.efures <= t

    def alloc(self, kind, ready, src):
        for k, e in enumerate(self.q[kind]):
            if e is None:
                n = Ent(kind, k, ready, src)
                self.q[kind][k] = n
                return n
        raise Refuse("%s queue full at %s (the interpreter would stop: reserved-instruction path)" % (kind, src))

    def normalise(self, dt, dw):
        """Shift to a new base dt cycles and dw writes later; drop ready cycles that can no longer stall."""
        for e in self.entries():
            e.ready -= dt
            if e.issue is not None:
                e.issue -= dt
            if e.seq is not None:
                e.seq -= dw
        self.vfr = {k: v - dt for k, v in self.vfr.items() if v - dt > 0}
        self.vir = {k: v - dt for k, v in self.vir.items() if v - dt > 0}
        self.accr = {k: v - dt for k, v in self.accr.items() if v - dt > 0}
        self.efures = self.efures - dt if self.efures is not None and self.efures - dt > 0 else None
        self.bk = {k: ((v[0] - dt, v[1] - dw) if isinstance(v, tuple) else v) for k, v in self.bk.items()}

    def describe(self):
        parts = []
        for e in self.entries():
            if e.kind == "vf":
                parts.append("vf%d.%s@%d(s%d)" % (e.reg, mask_str(e.live), e.ready, e.slot))
            elif e.kind == "vi":
                parts.append("vi%d@%d(s%d)%s" % (e.reg, e.ready, e.slot, "" if e.live else "-dead"))
            elif e.kind == "acc":
                parts.append("acc.%s@%d(s%d)" % (mask_str(e.live), e.ready, e.slot))
            elif e.kind == "flag":
                parts.append("%s@%d(s%d)" % (e.fk, e.ready, e.slot))
            else:
                parts.append("%s@%d(s%d)" % (e.kind, e.ready, e.slot))
        if self.xgk:
            parts.append("xgkick?")
        if self.backup:
            parts.append("vi-backup vi%d" % self.backup)
        return ", ".join(parts) or "empty"


class Seg:
    """Bookkeeping of one segment (a stretch of pairs with static offsets from the base cycle cyc)."""

    def __init__(self):
        self.vf = {}   # (reg, comp) -> (ready, seq) of the segment's last write
        self.vi = {}
        self.acc = {}
        self.nw = 0
        self.backup_rec = 0  # reg of the segment's last old-VI backup recording (value in bbv)
        self.last_upper = None
        self.efu_written = False

    def clone(self):
        n = Seg()
        n.vf, n.vi, n.acc = dict(self.vf), dict(self.vi), dict(self.acc)
        n.nw, n.backup_rec, n.last_upper, n.efu_written = self.nw, self.backup_rec, self.last_upper, self.efu_written
        return n


# ----------------------------------------------------------------------------------------------------------------
# The generator
# ----------------------------------------------------------------------------------------------------------------

class Gen:
    def __init__(self, base, code, entries, name, debug_bail=False, sink=False):
        self.base = base
        self.code = code
        self.end = base + len(code)
        self.name = name
        self.debug_bail = debug_bail
        # ER-379: runTight's walk: the bookkeeping of a block is not written at its end but carried in the state (St.bk)
        # to the exits that need it; runT's walk (sink=False) is ER-259's, unchanged.
        self.sink = sink
        self.sink_stats = {"carried": 0, "flushed": 0}
        # ER-379 (sink only): MAC liveness. Each fast-path FMAC gets an id (@M<id>@ in its template arguments) and each
        # MAC commit a tag (//@C<tag>@); a commit is live if it is the last one before an exit (a stub, a block end, the
        # run end) or a flag read (FMEQ / FMAND / FMOR); an FMAC computes its MAC if its entry is pending at an exit
        # (materialised, or carried over a block end) or its commit is live. tight_lines resolves both.
        self.dry = False
        self.mac_ids = 0
        self.mac_needed = set()
        self.mac_tags = {}
        self.mac_live = set()
        self.last_mac = None
        self.pairs = {}
        for off in range(0, len(code), 8):
            l = int.from_bytes(code[off:off + 4], "little")
            u = int.from_bytes(code[off + 4:off + 8], "little")
            self.pairs[base + off] = D.Pair(base + off, l, u)
        self.entries = entries
        self.leaders = set(entries)
        self.out = []
        self.stubs = []
        self.nstub = 0
        self.specs = {}       # (pc, key) -> label
        self.spec_count = {}  # pc -> count
        self.work = []
        self.report = []
        self.taken_vars = set()
        self.delay_state = None  # the boundary being emitted is a delay slot: ("branch", pc, target) / ("ebit",)
        self.stats = {"pairs": 0, "boundaries": 0, "stubs": 0}
        self.check_program()

    # -- checks ---------------------------------------------------------------------------------------------
    def check_program(self):
        for pc, p in sorted(self.pairs.items()):
            if p.d_bit or p.t_bit:
                raise Refuse("pair 0x%04X has a D / T bit" % pc)
            if p.up.reserved or p.lo.reserved:
                raise Refuse("pair 0x%04X: reserved encoding" % pc)
            ln = lower_name(p.lower, p.i_bit)
            if ln in ("JR", "JALR"):
                raise Refuse("pair 0x%04X: indirect jump %s" % (pc, ln))
            if p.lo.pipeline == D.P_BRANCH:
                tgt = (pc + 8 + D.imm11(p.lower) * 8) & 0x3FFF
                if not (self.base <= tgt < self.end):
                    raise Refuse("pair 0x%04X: branch target 0x%04X outside the window" % (pc, tgt))
                self.leaders.add(tgt)
                ds = self.pairs.get(pc + 8)
                if ds is None:
                    raise Refuse("pair 0x%04X: branch without a delay slot in the window" % pc)
                if ds.lo.pipeline == D.P_BRANCH or ds.e_bit:
                    raise Refuse("pair 0x%04X: branch or E bit in a delay slot" % pc)
                if pc + 16 < self.end:
                    self.leaders.add(pc + 16)
                if p.e_bit:
                    raise Refuse("pair 0x%04X: E bit on a branch" % pc)
            if p.e_bit:
                ds = self.pairs.get(pc + 8)
                if ds is None or ds.lo.pipeline == D.P_BRANCH or ds.e_bit:
                    raise Refuse("pair 0x%04X: E bit without a plain delay slot" % pc)
            if ln == "XGKICK" and self.pairs.get(pc - 8) and self.pairs[pc - 8].lo.pipeline == D.P_BRANCH:
                raise Refuse("pair 0x%04X: XGKICK in a delay slot" % pc)

    # -- emission helpers -----------------------------------------------------------------------------------
    def emit(self, line, out=None):
        (self.out if out is None else out).append(line)

    def emit_fast(self, call, out):
        """A fast-path site (ER-260): `if constexpr (kFast) call else ...` in runT, the call alone in runTight (ER-378)."""
        self.emit(Alt("    if constexpr (kFast) " + call, "    " + call), out)
        self.emit(Alt("    else"), out)

    def emit_commit(self, reg, queued, mask, out):
        """A VF / ACC commit: lane by lane in runT, one 16-byte merge in runTight (ER-378: a 16-byte read of the register
        right after four 4-byte writes has to wait until they reach the cache)."""
        for n, cc in enumerate(mask_lanes(mask)):
            self.emit(Alt("    %s[%d] = %s[%d];" % (reg, cc, queued, cc),
                          "    vu1f::storeDest<0x%Xu>(%s, _mm_loadu_ps(%s));" % (mask, reg, queued) if n == 0 else None), out)

    def mac_exit(self):
        """ER-379: an exit or a flag read here sees the MAC last committed: that commit is live."""
        if self.sink and not self.dry and self.last_mac is not None:
            self.mac_live.add(self.last_mac)

    def mac_pending(self, st):
        """ER-379: the FMAC entries pending here are handed over (materialised or carried): their MAC is needed."""
        if self.sink and not self.dry:
            self.mac_needed.update(e.mid for e in st.q["flag"] if e and e.mid is not None)

    def catch_up(self, t, out=None):
        self.emit("    if (xgAct) { const uint64_t T = cyc + %du; if (T > xg) { xgAct = c.xgkickCycles(T - xg); xg = T; } }"
                  % t, out)

    # -- commits ----------------------------------------------------------------------------------------------
    def commit_at(self, st, r, out, at_top):
        """The interpreter's commitReadyPipelines at cycle r (after advancing to it). Returns True if a store
        committed while an XGKICK may be in flight (the next boundary checks the overlap flag)."""
        stored = False
        for e in st.q["flag"]:
            if e and e.ready == r:
                k = e.slot
                if e.wm:
                    if self.sink and not self.dry:  # ER-379: resolved by tight_lines (dropped if dead)
                        tag = len(self.mac_tags)
                        self.mac_tags[tag] = e.mid
                        self.last_mac = tag
                        self.emit("    s.mac = flm[%d]; //@C%d@" % (k, tag), out)
                    else:
                        self.emit("    s.mac = flm[%d];" % k, out)
                if e.ws:
                    self.emit("    s.status = vu1x::statusAfterFmac(s.status, fls[%d], flx[%d]);" % (k, k), out)
                if e.wst:
                    self.emit("    s.status = vu1x::statusAfterFsset(s.status, 0x%03Xu);" % e.fsst, out)
                if e.wc:
                    self.emit("    s.clip = flc[%d];" % k, out)
                st.q["flag"][k] = None
        if st.fdiv and st.fdiv.ready == r:
            self.emit("    s.q = qv; s.status = vu1x::statusAfterQ(s.status, qdi);", out)
            st.fdiv = None
        for e in st.q["efu"]:
            if e and e.ready == r:
                self.emit("    s.p = pvq[%d];" % e.slot, out)
                st.q["efu"][e.slot] = None
        for e in st.q["store"]:
            if e and e.ready == r:
                if not at_top:
                    raise Refuse("a store commits inside a stall at %s (not expected; the overlap rule assumes not)"
                                 % e.src)
                if st.xgk:
                    self.catch_up(r - 1, out)
                k = e.slot
                lanes = mask_lanes(e.mask)
                if lanes:
                    text = "    { uint8_t *const a = mem + sta[%d]; %s }" % (k, " ".join(
                        "std::memcpy(a + %d, &stw[%d][%d], 4);" % (4 * cc, k, cc) for cc in lanes))
                    self.emit(Alt(text, "    std::memcpy(mem + sta[%d], stw[%d], 16);" % (k, k)) if len(lanes) == 4 else text, out)
                if st.xgk:
                    self.emit("    if (xgAct && (((sta[%d] - xgSrc) & 0x3FF0u) < xgTot || xgTot >= 0x4000u)) ovl = true;"
                              % k, out)
                    stored = True
                st.q["store"][k] = None
        for e in st.q["vf"]:
            if e and e.ready == r:
                self.emit_commit("s.vf[%d]" % e.reg, "vfq[%d]" % e.slot, e.live, out)
                st.q["vf"][e.slot] = None
        for e in st.q["vi"]:
            if e and e.ready == r:
                if e.live:
                    self.emit("    s.vi[%d] = vu1x::viCommit(viq[%d]);" % (e.reg, e.slot), out)
                st.q["vi"][e.slot] = None
        for e in st.q["acc"]:
            if e and e.ready == r:
                self.emit_commit("s.acc", "accq[%d]" % e.slot, e.live, out)
                st.q["acc"][e.slot] = None
        return stored

    # -- bookkeeping and bail-out stubs -----------------------------------------------------------------------
    @staticmethod
    def seg_map(seg):
        """ER-379: a segment's bookkeeping as St.bk entries (offsets relative to the segment's base)."""
        m = {("vf", reg, cc): v for (reg, cc), v in seg.vf.items()}
        m.update({("vi", reg): v for reg, v in seg.vi.items()})
        m.update({("acc", cc): v for cc, v in seg.acc.items()})
        if seg.backup_rec:
            m["backup"] = seg.backup_rec
        if seg.last_upper is not None:
            m["upper"] = seg.last_upper
        return m

    def write_bk(self, m, out):
        """ER-379: the B writes of St.bk-style entries (offsets may be negative once carried across a base)."""
        def at(base, n):
            return "%s + %du" % (base, n) if n >= 0 else "%s - %du" % (base, -n)
        for key in sorted((k for k in m if isinstance(k, tuple)), key=lambda k: ({"vf": 0, "vi": 1, "acc": 2}[k[0]],) + k[1:]):
            rd, sq = m[key]
            if key[0] == "vf":
                ix = key[1] * 4 + key[2]
                self.emit("    B.vfReady[%d] = %s; B.vfLatest[%d] = %s;" % (ix, at("cyc", rd), ix, at("seq", sq)), out)
            elif key[0] == "vi":
                self.emit("    B.viReady[%d] = %s; B.viLatest[%d] = %s;" % (key[1], at("cyc", rd), key[1], at("seq", sq)), out)
            else:
                self.emit("    B.accReady[%d] = %s; B.accLatest[%d] = %s;" % (key[1], at("cyc", rd), key[1], at("seq", sq)), out)
        if "backup" in m:
            self.emit("    *B.branchBackupReg = %du; *B.branchBackupValue = bbv;" % m["backup"], out)

    def bookkeeping_at_exit(self, st, seg, out):
        """The bookkeeping an exit writes: the segment's (ER-259), and with sink also what the blocks before carried and
        the segment did not rewrite (ER-379). Returns the last upper word to write at the exit, or None."""
        if not self.sink:
            self.bookkeeping(seg, out)
            return seg.last_upper
        m = dict(st.bk)
        m.update(self.seg_map(seg))
        self.write_bk({k: v for k, v in m.items() if k != "upper"}, out)
        return m.get("upper")

    def bookkeeping(self, seg, out):
        for (reg, cc), (rd, sq) in sorted(seg.vf.items()):
            self.emit("    B.vfReady[%d] = cyc + %du; B.vfLatest[%d] = seq + %du;" % (reg * 4 + cc, rd, reg * 4 + cc, sq),
                      out)
        for reg, (rd, sq) in sorted(seg.vi.items()):
            self.emit("    B.viReady[%d] = cyc + %du; B.viLatest[%d] = seq + %du;" % (reg, rd, reg, sq), out)
        for cc, (rd, sq) in sorted(seg.acc.items()):
            self.emit("    B.accReady[%d] = cyc + %du; B.accLatest[%d] = seq + %du;" % (cc, rd, cc, sq), out)
        if seg.backup_rec:
            self.emit("    *B.branchBackupReg = %du; *B.branchBackupValue = bbv;" % seg.backup_rec, out)

    def materialise(self, st, seg, t, out):
        """Fill the interpreter's queues slot by slot (the state at the boundary of cycle cyc + t)."""
        self.mac_pending(st)
        for e in st.entries():
            k = e.slot
            if e.kind == "vf":
                self.emit("    c.putVf(%d, cyc + %du, seq + %d, %d, 0x%X, vfq[%d]);" % (k, e.ready, e.seq, e.reg, e.mask, k),
                          out)
            elif e.kind == "vi":
                self.emit("    c.putVi(%d, cyc + %du, seq + %d, %d, viq[%d]);" % (k, e.ready, e.seq, e.reg, k), out)
            elif e.kind == "acc":
                self.emit("    c.putAcc(%d, cyc + %du, seq + %d, 0x%X, accq[%d]);" % (k, e.ready, e.seq, e.mask, k), out)
            elif e.kind == "flag":
                if e.fk == "fmac":
                    vals = "flm[%d], fls[%d], flx[%d], 0u" % (k, k, k)
                elif e.fk == "fsset":
                    vals = "0u, 0x%03Xu, 0u, 0u" % e.fsst
                else:
                    vals = "0u, 0u, 0u, flc[%d]" % k
                self.emit("    { vu1rc::Ctx::FlagEntry f; f.issueCycle = cyc + %d; f.readyCycle = cyc + %du; "
                          "f.mac = %s; f.status = %s; f.extraSticky = %s; f.clip = %s; f.writesMac = %s; "
                          "f.writesStatus = %s; f.writesSticky = %s; f.writesClip = %s; c.putFlags(%d, f); }"
                          % ((e.issue, e.ready) + tuple(vals.split(", ")) +
                             tuple("true" if b else "false" for b in (e.wm, e.ws, e.wst, e.wc)) + (k,)), out)
            elif e.kind == "fdiv":
                self.emit("    c.putQ(cyc + %du, qv, qdi);" % e.ready, out)
            elif e.kind == "efu":
                self.emit("    c.putP(%d, cyc + %du, pvq[%d]);" % (k, e.ready, k), out)
            elif e.kind == "store":
                raise Refuse("a store pending at a boundary (%s)" % e.src)

    def stub(self, st, seg, t, pc, reason, first_of_run=False):
        """A bail-out at the boundary of pair pc (loop top at cyc + t): the interpreter's state there."""
        self.nstub += 1
        label = "X%d" % self.nstub
        out = self.stubs
        self.emit("%s: // bail-out at 0x%04X (%s); pending: %s" % (label, pc, reason, st.describe()), out)
        if first_of_run:
            self.emit("    ++g_count.bail[%d];" % REASONS[reason], out)
            self.emit("    return vu1rc::Exit::NotHandled; // nothing done yet", out)
            return label
        self.mac_exit()
        self.emit(TightOnly(WRITE_BACK), out)  # ER-379: runTight's value homes into m_state first
        if st.xgk:
            self.catch_up(t, out)
        upper = self.bookkeeping_at_exit(st, seg, out)
        self.emit("    *B.branchBackupValid = %s;" % ("true" if st.backup else "false"), out)
        self.emit("    c.setCycle(cyc + %du);" % t, out)
        self.materialise(st, seg, t, out)
        self.emit("    *B.workingClip = wclip;", out)
        if upper is not None:
            self.emit("    *B.currentUpper = 0x%08Xu;" % upper, out)
        # ER-104's hint as the interpreter holds it at a boundary: the earliest ready cycle still queued (~0 if none);
        # runLoop may exit before its next commit pass (a bail-out at the budget end), so it must be exact
        readies = [e.ready for e in st.entries()]
        hint = ("cyc + %du" % min(readies)) if readies else "~0ull"
        self.emit("    *B.nextWriteSequence = seq + %du; *B.nextCommitCycle = %s;" % (seg.nw, hint), out)
        if self.delay_state:
            # a delay-slot boundary: the branch (or E bit) of the pair before is in flight, as runLoop leaves it
            if self.delay_state[0] == "branch":
                _k, bpc, tgt = self.delay_state
                self.emit("    if (taken%04X) { s.branchPending = true; s.branchTarget = 0x%04Xu; s.branchDelay = 0u; }"
                          % (bpc, tgt), out)
            else:
                self.emit("    s.ebit = true;", out)
        self.emit("    s.pc = 0x%04Xu;" % pc, out)
        self.emit("    ++g_count.bail[%d];" % REASONS[reason], out)
        self.emit("    return vu1rc::Exit::Bailout;", out)
        return label

    # -- one pair ---------------------------------------------------------------------------------------------
    def pair(self, p, st, seg, top, out):
        """Emits pair p whose loop top is cycle cyc + top (top commits done). Returns its issue offset."""
        up, lo = p.up, p.lo
        ln = lower_name(p.lower, p.i_bit)
        ready = top
        for us in (up, lo):
            for reg, lanes in us.vf_read:
                for cc in mask_lanes(lanes):
                    ready = max(ready, st.vfr.get((reg, cc), 0))
            for reg in range(1, 16):
                if us.vi_read & (1 << reg):
                    ready = max(ready, st.vir.get(reg, 0))
            for cc in mask_lanes(us.acc_read):
                ready = max(ready, st.accr.get(cc, 0))
        if lo.pipeline == D.P_FDIV and st.fdiv:
            ready = max(ready, st.fdiv.ready)
        if lo.pipeline == D.P_EFU and st.efures is not None:
            ready = max(ready, st.efures)
        if lo.wait_q and st.fdiv:
            ready = max(ready, st.fdiv.ready)
        if lo.wait_p:
            for e in st.q["efu"]:
                if e:
                    ready = max(ready, e.ready)
        issue = ready
        if issue > top:
            self.emit("    // stall %d" % (issue - top), out)
        for r in range(top + 1, issue + 1):
            self.commit_at(st, r, out, at_top=False)
        self.stats["pairs"] += 1
        self.emit("    // %04X  %s | %s%s" % (p.pc, upper_desc(p.upper), ln, "  (issue +%d)" % issue), out)
        src = "0x%04X" % p.pc
        backup_before = st.backup

        # ---- upper (execUpper; m_currentUpperInstruction) ----
        u = p.upper
        dest, fs, ft, fd = D.DEST(u), D.FS(u), D.FT(u), D.FD(u)
        kind = fmac_kind(u)
        upper_val = None   # C++ array holding the upper's queued VF / ACC value
        flag_up = None
        if kind:
            form, srcop, bc = kind
            to_acc = (u & 0x3F) >= 0x3C
            if dest:
                if not to_acc and fd == 0:
                    raise Refuse("%s: FMAC writes vf0 directly" % src)
                flag_up = st.alloc("flag", issue + 4, src)
                flag_up.issue, flag_up.fk, flag_up.wm, flag_up.ws = issue, "fmac", True, True
                k = flag_up.slot
                tmp = "uv"
                dst = "s.acc" if to_acc else "s.vf[%d]" % fd
                fast = form in FAST_FORMS and srcop in FAST_SRCS
                macarg = ""
                if fast and self.sink and not self.dry:  # ER-379: whether it computes MAC, resolved by tight_lines
                    flag_up.mid = self.mac_ids
                    self.mac_ids += 1
                    macarg = ", @M%d@" % flag_up.mid
                if fast:  # ER-260: the fast path (vu1f, ps2_vu1_fast.h); the else branch is ER-259's text unchanged
                    self.emit_fast("{ std::memcpy(%s, %s, 16); vu1f::fmac<vu1x::FmacForm::%s, "
                                   "vu1x::FmacSrc::%s, 0x%Xu, %du%s>(s.vf[%d], s.vf[%d], s.acc, s.q, s.i, %s, flm[%d], fls[%d], "
                                   "flx[%d]); }" % (tmp, dst, form, srcop, dest, bc, macarg, fs, ft, tmp, k, k, k), out)
                slow = Alt if fast else str  # with a fast path, runTight leaves ER-259's text out
                self.emit(slow("    { vu1x::FmacLanes L; vu1x::fmac<vu1x::FmacForm::%s, vu1x::FmacSrc::%s>(0x%X, %d, s.vf[%d], "
                               "s.vf[%d], s.acc, s.q, s.i, L);" % (form, srcop, dest, bc, fs, ft)), out)
                self.emit(slow("      vu1x::fmacMacStatus(L.laneFlags, 0x%X, flm[%d], fls[%d]); flx[%d] = L.extraSticky;"
                               % (dest, k, k, k)), out)
                self.emit(slow("      std::memcpy(%s, %s, 16); %s }" % (tmp, dst, " ".join(
                    "%s[%d] = L.value[%d];" % (tmp, cc, cc) for cc in mask_lanes(dest)))), out)
                upper_val = tmp
        else:
            op = u & 0x3F
            sp = D.upper_special(u) if op >= 0x3C else None
            vd = None
            exprs = None
            fast_call = None  # ER-260: the vu1f call writing uv's dest lanes (after the memcpy), or None
            if op in (0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17):
                fn = "maxValue" if op < 0x14 else "miniValue"
                vd = fd
                bcx = "vu1x::normalizeOperand(s.vf[%d][%d])" % (ft, op & 3)
                exprs = lambda cc: "vu1x::%s(vu1x::normalizeOperand(s.vf[%d][%d]), bcv)" % (fn, fs, cc)
                pre = "const float bcv = %s;" % bcx
                fast_call = "vu1f::maxMini<%s, 0u, 0x%Xu, %du>(s.vf[%d], s.vf[%d], s.i, uv);" % (
                    "true" if op < 0x14 else "false", dest, op & 3, fs, ft)
            elif op in (0x1D, 0x1F):
                fn = "maxValue" if op == 0x1D else "miniValue"
                vd = fd
                pre = "const float bcv = vu1x::normalizeOperand(s.i);"
                exprs = lambda cc: "vu1x::%s(vu1x::normalizeOperand(s.vf[%d][%d]), bcv)" % (fn, fs, cc)
                fast_call = "vu1f::maxMini<%s, 1u, 0x%Xu, 0u>(s.vf[%d], s.vf[%d], s.i, uv);" % (
                    "true" if op == 0x1D else "false", dest, fs, ft)
            elif op in (0x2B, 0x2F):
                fn = "maxValue" if op == 0x2B else "miniValue"
                vd = fd
                pre = ""
                exprs = lambda cc: "vu1x::%s(vu1x::normalizeOperand(s.vf[%d][%d]), vu1x::normalizeOperand(s.vf[%d][%d]))" \
                    % (fn, fs, cc, ft, cc)
                fast_call = "vu1f::maxMini<%s, 2u, 0x%Xu, 0u>(s.vf[%d], s.vf[%d], s.i, uv);" % (
                    "true" if op == 0x2B else "false", dest, fs, ft)
            elif sp is not None and 0x10 <= sp <= 0x13:
                vd, pre = ft, ""
                sh = (0, 4, 12, 15)[sp - 0x10]
                exprs = lambda cc: "vu1x::itof<%d>(s.vf[%d][%d])" % (sh, fs, cc)
            elif sp is not None and 0x14 <= sp <= 0x17:
                vd, pre = ft, ""
                sh = (0, 4, 12, 15)[sp - 0x14]
                exprs = lambda cc: "vu1x::ftoi<%d>(vu1x::normalizeOperand(s.vf[%d][%d]))" % (sh, fs, cc)
                fast_call = "vu1f::ftoi<%du, 0x%Xu>(s.vf[%d], uv);" % (sh, dest, fs)
            elif sp == 0x1D:
                vd, pre = ft, ""
                exprs = lambda cc: "vu1x::absValue(vu1x::normalizeOperand(s.vf[%d][%d]))" % (fs, cc)
            elif sp == 0x1F:
                flag_up = st.alloc("flag", issue + 4, src)
                flag_up.issue, flag_up.fk, flag_up.wc = issue, "clip", True
                self.emit("    wclip = vu1x::clipShift(wclip, vu1x::clipFlags(s.vf[%d][0], s.vf[%d][1], s.vf[%d][2], "
                          "s.vf[%d][3])); flc[%d] = wclip;" % (fs, fs, fs, ft, flag_up.slot), out)
            elif sp in (0x2F, 0x30):
                pass
            else:
                raise Refuse("%s: upper op not handled (%s)" % (src, upper_desc(u)))
            if vd is not None and dest:
                if vd == 0:
                    raise Refuse("%s: upper op writes vf0 directly" % src)
                if fast_call:  # ER-260: the fast path; the else branch is ER-259's text unchanged
                    self.emit_fast("{ std::memcpy(uv, s.vf[%d], 16); %s }" % (vd, fast_call), out)
                slow = Alt if fast_call else str
                self.emit(slow("    { %s std::memcpy(uv, s.vf[%d], 16); %s }" % (pre, vd, " ".join(
                    "uv[%d] = %s;" % (cc, exprs(cc)) for cc in mask_lanes(dest)))), out)
                upper_val = "uv"
        if bool(up.vf_write[0] != 0 or up.acc_write) != (upper_val is not None):
            raise Refuse("%s: upper write does not match the decode" % src)

        # ---- lower (execLower), reading the committed registers ----
        l = p.lower
        vft, vfs = D.FT(l), D.FS(l)
        vit, vis, vid = D.VIT(l), D.VIS(l), D.VID(l)
        ldest = D.DEST(l)
        lower_val = None   # C++ array of the lower's VF value
        vi_val = None      # C++ expression of the lower's VI value
        store = None       # (addr expr, words expr list, mask)
        branch = None
        kick = None
        flag_lo = None
        efu = None
        i_imm = None
        if p.i_bit:
            i_imm = normalize_operand_bits(l)
        elif ln == "NOP":
            pass
        elif ln in ("LQ", "LQI", "LQD"):
            if ln == "LQ":
                addr = "vu1x::lsuAddress(s.vi[%d], %d, 0x4000u)" % (vis, D.imm11(l))
            elif ln == "LQI":
                addr = "vu1x::lsuAddressReg(s.vi[%d], 0x4000u)" % vis
                if vis:
                    vi_val = "vu1x::viIncrement(s.vi[%d])" % vis
            else:
                if vis:
                    vi_val = "vu1x::viDecrement(s.vi[%d])" % vis
                    addr = "vu1x::lsuAddressReg(vu1x::viDecrement(s.vi[%d]), 0x4000u)" % vis
                else:
                    addr = "vu1x::lsuAddressReg(s.vi[0], 0x4000u)"
            if ldest and vft:
                if p.suppressed_lower_vf != vft:
                    text = "    { const uint32_t a = %s; std::memcpy(lv, s.vf[%d], 16); %s }" % (addr, vft, " ".join(
                        "std::memcpy(&lv[%d], mem + a + %d, 4);" % (cc, 4 * cc) for cc in mask_lanes(ldest)))
                    self.emit(Alt(text, "    std::memcpy(lv, mem + %s, 16);" % addr) if ldest == 0xF else text, out)
                    lower_val = "lv"
            elif ldest and vft == 0:
                raise Refuse("%s: %s writes vf0 directly" % (src, ln))
        elif ln in ("SQ", "SQI", "SQD", "ISW", "ISWR"):
            if ln == "SQ":
                addr = "vu1x::lsuAddress(s.vi[%d], %d, 0x4000u)" % (vit, D.imm11(l))
                words = "vf%d" % vfs
            elif ln == "SQI":
                addr = "vu1x::lsuAddressReg(s.vi[%d], 0x4000u)" % vit
                words = "vf%d" % vfs
                if vit:
                    vi_val = "vu1x::viIncrement(s.vi[%d])" % vit
            elif ln == "SQD":
                words = "vf%d" % vfs
                if vit:
                    vi_val = "vu1x::viDecrement(s.vi[%d])" % vit
                    addr = "vu1x::lsuAddressReg(vu1x::viDecrement(s.vi[%d]), 0x4000u)" % vit
                else:
                    addr = "vu1x::lsuAddressReg(s.vi[0], 0x4000u)"
            elif ln == "ISW":
                addr = "vu1x::lsuAddress(s.vi[%d], %d, 0x4000u)" % (vis, D.imm11(l))
                words = "isw%d" % vit
            else:
                addr = "vu1x::lsuAddressReg(s.vi[%d], 0x4000u)" % vis
                words = "isw%d" % vit
            store = (addr, words, ldest)
        elif ln == "ILW":
            if vit:
                vi_val = ("[&] { uint32_t w; std::memcpy(&w, mem + vu1x::lsuAddress(s.vi[%d], %d, 0x4000u) + %du, 4); "
                          "return vu1x::ilwValue(w); }()" % (vis, D.imm11(l), 4 * (0 if ldest & 8 else 1 if ldest & 4 else 2 if ldest & 2 else 3)))
        elif ln == "ILWR":
            if vit:
                vi_val = ("[&] { uint32_t w; std::memcpy(&w, mem + vu1x::lsuAddressReg(s.vi[%d], 0x4000u) + %du, 4); "
                          "return vu1x::ilwValue(w); }()" % (vis, 4 * (0 if ldest & 8 else 1 if ldest & 4 else 2 if ldest & 2 else 3)))
        elif ln in ("IADDIU", "ISUBIU"):
            if vit:
                vi_val = "vu1x::%s(s.vi[%d], %d)" % (ln.lower(), vis, imm15(l))
        elif ln in ("IADD", "ISUB", "IAND", "IOR"):
            if vid:
                vi_val = "vu1x::%s(s.vi[%d], s.vi[%d])" % (ln.lower(), vis, vit)
        elif ln == "IADDI":
            if vit:
                vi_val = "vu1x::iaddi(s.vi[%d], %d)" % (vis, imm5(l))
        elif ln in ("FCEQ", "FCAND", "FCOR"):
            vi_val = "vu1x::%s(s.clip, 0x%06Xu)" % (ln.lower(), l & 0xFFFFFF)
        elif ln == "FCGET":
            if vit:
                vi_val = "vu1x::fcget(s.clip)"
        elif ln in ("FSEQ", "FSAND", "FSOR"):
            if vit:
                vi_val = "vu1x::%s(s.status, 0x%03Xu)" % (ln.lower(), imm12(l))
        elif ln in ("FMEQ", "FMAND", "FMOR"):
            self.mac_exit()  # ER-379: reads the committed MAC
            if vit:
                vi_val = "vu1x::%s(s.mac, s.vi[%d])" % (ln.lower(), vis)
        elif ln == "FCSET":
            for e in st.q["flag"]:
                if e and e.issue == issue:
                    e.wc = False
            self.emit("    wclip = vu1x::fcsetClip(0x%06Xu);" % (l & 0xFFFFFF), out)
            flag_lo = st.alloc("flag", issue + 4, src)
            flag_lo.issue, flag_lo.fk, flag_lo.wc = issue, "fcset", True
            self.emit("    flc[%d] = wclip;" % flag_lo.slot, out)
        elif ln == "FSSET":
            for e in st.q["flag"]:
                if e and e.issue == issue:
                    e.ws = False
            flag_lo = st.alloc("flag", issue + 4, src)
            flag_lo.issue, flag_lo.fk, flag_lo.wst = issue, "fsset", True
            flag_lo.fsst = imm12(l) & 0xFC0
        elif ln == "MTIR":
            if vit:
                vi_val = "vu1x::mtirValue(vu1x::bitsOf(s.vf[%d][%d]))" % (vfs, (l >> 21) & 3)
        elif ln in ("MOVE", "MR32", "MFIR", "MFP", "RGET", "RNEXT"):
            if ln == "RNEXT":
                self.emit("    s.r = vu1x::rnext(s.r);", out)
            if ldest and vft:
                if p.suppressed_lower_vf != vft:
                    if ln == "MOVE":
                        vals = ["s.vf[%d][%d]" % (vfs, cc) for cc in LANES]
                    elif ln == "MR32":
                        vals = ["s.vf[%d][%d]" % (vfs, (cc + 1) & 3) for cc in LANES]
                    elif ln == "MFIR":
                        vals = ["vu1x::floatOf(static_cast<uint32_t>(vu1x::mfirValue(s.vi[%d])))" % vis] * 4
                    elif ln == "MFP":
                        vals = ["s.p"] * 4
                    else:
                        vals = ["vu1x::floatOf(s.r)"] * 4
                    self.emit("    { std::memcpy(lv, s.vf[%d], 16); %s }" % (vft, " ".join(
                        "lv[%d] = %s;" % (cc, vals[cc]) for cc in mask_lanes(ldest))), out)
                    lower_val = "lv"
            elif ldest and vft == 0:
                raise Refuse("%s: %s writes vf0 directly" % (src, ln))
        elif ln in ("RINIT", "RXOR"):
            comp = (l >> 21) & 3
            if ln == "RINIT":
                self.emit("    s.r = vu1x::rinit(vu1x::bitsOf(s.vf[%d][%d]));" % (vfs, comp), out)
            else:
                self.emit("    s.r = vu1x::rxor(s.r, vu1x::bitsOf(s.vf[%d][%d]));" % (vfs, comp), out)
        elif ln in ("DIV", "SQRT", "RSQRT"):
            fsf, ftf = (l >> 21) & 3, (l >> 23) & 3
            if ln == "DIV":
                call = "vu1x::divValue(s.vf[%d][%d], s.vf[%d][%d], di)" % (vfs, fsf, vft, ftf)
            elif ln == "SQRT":
                call = "vu1x::sqrtValue(s.vf[%d][%d], di)" % (vft, ftf)
            else:
                call = "vu1x::rsqrtValue(s.vf[%d][%d], s.vf[%d][%d], di)" % (vfs, fsf, vft, ftf)
            if st.fdiv:
                raise Refuse("%s: FDIV issued with one pending" % src)
            self.emit("    { uint32_t di = 0u; qv = vu1x::scalarQueueValue(%s); qdi = di & 0x30u; }" % call, out)
            e = Ent("fdiv", 0, issue + lo.latency, src)
            st.fdiv = e
        elif ln in ("WAITQ", "WAITP"):
            pass
        elif ln in EFU_FN:
            comp = (l >> 21) & 3
            fn = EFU_FN[ln]
            if ln in ("ESADD", "ERSADD", "ELENG", "ERLENG"):
                args = "s.vf[%d][0], s.vf[%d][1], s.vf[%d][2]" % (vfs, vfs, vfs)
            elif ln == "EATANxy":
                args = "s.vf[%d][0], s.vf[%d][1]" % (vfs, vfs)
            elif ln == "EATANxz":
                args = "s.vf[%d][0], s.vf[%d][2]" % (vfs, vfs)
            elif ln == "ESUM":
                args = "s.vf[%d]" % vfs
            else:
                args = "s.vf[%d][%d]" % (vfs, comp)
            efu = st.alloc("efu", issue + lo.latency, src)
            self.emit("    pvq[%d] = vu1x::scalarQueueValue(vu1x::%s(%s));" % (efu.slot, fn, args), out)
            st.efures = issue + lo.latency - 1
            self.emit("    *B.efuResourceReady = cyc + %du;" % (issue + lo.latency - 1), out)
        elif ln in ("XTOP", "XITOP"):
            if vit:
                vi_val = "vu1x::xtop(s.%s)" % ("top" if ln == "XTOP" else "itop")
        elif ln == "XGKICK":
            kick = vis
        elif ln in ("B", "BAL") or ln in COND_BRANCH:
            if ln == "BAL" and vit:
                vi_val = "%d" % (((p.pc + 16) // 8))
            branch = ln
        else:
            raise Refuse("%s: lower op not handled (%s)" % (src, ln))

        # the branch condition (readBranchVi: the old value right after a write that delays the next branch read)
        cond = None
        if branch:
            def rb(reg):
                if reg == 0:
                    return "0"
                if backup_before == reg:
                    return "static_cast<int16_t>(bbv)"
                return "static_cast<int16_t>(s.vi[%d])" % reg
            a, b = rb(vis), rb(vit)
            cond = {"B": "true", "BAL": "true", "IBEQ": "%s == %s" % (a, b), "IBNE": "%s != %s" % (a, b),
                    "IBLTZ": "%s < 0" % a, "IBGTZ": "%s > 0" % a, "IBLEZ": "%s <= 0" % a, "IBGEZ": "%s >= 0" % a}[branch]
            self.taken_vars.add(p.pc)
            self.emit("    taken%04X = %s;" % (p.pc, cond), out)

        # the store's queued words (taken at issue from the committed registers)
        if store:
            addr, words, smask = store
            ent = st.alloc("store", issue + 1, src)
            k = ent.slot
            ent.mask = smask
            if words.startswith("vf"):
                self.emit("    sta[%d] = %s; std::memcpy(stw[%d], s.vf[%s], 16);" % (k, addr, k, words[2:]), out)
            else:
                self.emit("    { sta[%d] = %s; const uint32_t w = vu1x::iswWord(s.vi[%s]); stw[%d][0] = stw[%d][1] = "
                          "stw[%d][2] = stw[%d][3] = w; }" % (k, addr, words[3:], k, k, k, k), out)

        # the XGKICK start (prescan done at the boundary)
        if kick is not None:
            self.emit("    c.setCycle(cyc + %du); c.xgkickStart(static_cast<uint32_t>(static_cast<uint16_t>(s.vi[%d]))); "
                      "xgAct = true; xg = cyc + %du; xgIss = xg; xgSrc = nSrc; xgTot = nTot; ++g_count.kicks;"
                      % (issue, kick, issue), out)
            st.xgk = True

        # queue writes in runLoop's order: upper VF, lower VF (distinct), ACC, VI; latest-write marks
        def vf_write(reg, mask, val, lat):
            ent = st.alloc("vf", issue + lat, src)
            seg.nw += 1
            ent.seq, ent.reg, ent.mask, ent.live = seg.nw, reg, mask, mask
            for other in st.q["vf"]:
                if other and other is not ent and other.reg == reg:
                    other.live &= ~mask
            self.emit("    std::memcpy(vfq[%d], %s, 16);" % (ent.slot, val), out)
            for cc in mask_lanes(mask):
                seg.vf[(reg, cc)] = (issue + lat, seg.nw)

        if p.has_upper_write():
            reg, mask = up.vf_write
            vf_write(reg, mask, upper_val, up.vf_lat())
        if p.has_distinct_lower_write():
            reg, mask = lo.vf_write
            if lower_val is None:
                raise Refuse("%s: lower VF write without a value" % src)
            vf_write(reg, mask, lower_val, lo.vf_lat())
        if up.acc_write:
            ent = st.alloc("acc", issue + 1, src)
            seg.nw += 1
            ent.seq, ent.mask, ent.live = seg.nw, up.acc_write, up.acc_write
            for other in st.q["acc"]:
                if other and other is not ent:
                    other.live &= ~up.acc_write
            self.emit("    std::memcpy(accq[%d], uv, 16);" % ent.slot, out)
            for cc in mask_lanes(up.acc_write):
                seg.acc[cc] = (issue + 1, seg.nw)
        wvi = p.written_vi()
        if wvi:
            if vi_val is None:
                raise Refuse("%s: VI write without a value" % src)
            ent = st.alloc("vi", issue + lo.vi_lat(), src)
            seg.nw += 1
            ent.seq, ent.reg, ent.live = seg.nw, wvi, True
            for other in st.q["vi"]:
                if other and other is not ent and other.reg == wvi:
                    other.live = False
            self.emit("    viq[%d] = %s;" % (ent.slot, vi_val), out)
        elif vi_val is not None and lo.vi_write:
            raise Refuse("%s: VI value without the decode's write" % src)

        # markPairWrites: ready cycles (lower VF unless suppressed, upper VF, every VI bit, ACC + 1)
        if p.has_lower_write():
            reg, mask = lo.vf_write
            for cc in mask_lanes(mask):
                st.vfr[(reg, cc)] = issue + lo.vf_lat()
        if p.has_upper_write():
            reg, mask = up.vf_write
            for cc in mask_lanes(mask):
                st.vfr[(reg, cc)] = issue + up.vf_lat()
        for reg in range(1, 16):
            if lo.vi_write & (1 << reg):
                st.vir[reg] = issue + lo.vi_lat()
                if reg != wvi:
                    raise Refuse("%s: more than one VI written" % src)
                seg.vi[reg] = (issue + lo.vi_lat(), seg.nw)
        for cc in mask_lanes(up.acc_write):
            st.accr[cc] = issue + 1

        # the old-VI backup (recordViWriteForBranch), valid for the next pair only
        if wvi and lo.delays_branch:
            self.emit("    bbv = s.vi[%d];" % wvi, out)
            st.backup = wvi
            seg.backup_rec = wvi
        else:
            st.backup = 0
        if i_imm is not None:
            self.emit("    s.i = vu1x::floatOf(0x%08Xu);" % i_imm, out)
        seg.last_upper = p.upper
        return issue, branch

    # -- a block specialisation -------------------------------------------------------------------------------
    def label_for(self, pc, st, entry=False):
        """The label of block pc in state st (a new specialisation if needed). Entry blocks are never shared with
        blocks reached inside a run: their first boundary may return NotHandled."""
        key = (pc, st.key(), entry)
        if key in self.specs:
            return self.specs[key], False
        n = self.spec_count.get(pc, 0)
        if n >= CAP_STATES:
            return None, False
        self.spec_count[pc] = n + 1
        label = ("E%04X" % pc) if entry else ("L%04X_%d" % (pc, n))
        self.specs[key] = label
        self.work.append((pc, st.clone(), label, entry))
        return label, True

    def boundary_checks(self, st, seg, top, pc, out, ovl_pending):
        """Checks at a pair boundary (not a segment start): the overlap flag, the debug bail-out."""
        self.stats["boundaries"] += 1
        if ovl_pending:
            if st.xgk:
                self.catch_up(top, out)
            lab = self.stub(st, seg.clone(), top, pc, "overlap")
            self.emit("    if (ovl) goto %s;" % lab, out)
        if self.debug_bail:
            lab = self.stub(st, seg.clone(), top, pc, "debug")
            self.emit("    if (vu1gen::debugBail(0x%04Xu, \"%s\")) goto %s;" % (pc, lab, lab), out)

    def segment_pairs(self, pc0):
        """The pairs of the block at pc0 up to its end: (list of pcs, kind, info)."""
        pcs = []
        pc = pc0
        while True:
            p = self.pairs.get(pc)
            if p is None:
                raise Refuse("block 0x%04X runs past the window" % pc0)
            pcs.append(pc)
            if p.lo.pipeline == D.P_BRANCH:
                pcs.append(pc + 8)
                return pcs, "branch", pc
            if p.e_bit:
                pcs.append(pc + 8)
                return pcs, "end", pc
            pc += 8
            if pc in self.leaders:
                return pcs, "fall", pc

    def static_issues(self, pcs, st):
        """Dry run of the walk for issue offsets (the budget check of a segment); stops at a dynamic XGKICK."""
        st = st.clone()
        seg = Seg()
        sink = []
        top, last, dyn = 0, 0, None
        saved = (self.stats["pairs"], self.nstub, list(self.stubs))
        dry_before, self.dry = self.dry, True  # ER-379: no MAC ids or tags in a dry run
        for idx, pc in enumerate(pcs):
            p = self.pairs[pc]
            if lower_name(p.lower, p.i_bit) == "XGKICK" and st.xgk and st.nothing_pending(top) and idx > 0:
                dyn = idx
                break
            issue, _ = self.pair(p, st, seg, top, sink)
            last = issue
            self.commit_at(st, issue + 1, sink, at_top=True)
            top = issue + 1
        self.stats["pairs"], self.nstub, self.stubs = saved[0], saved[1], saved[2]
        self.dry = dry_before
        return last, dyn

    def block(self, pc0, st, label, is_entry):
        out = self.out
        pcs, kind, info = self.segment_pairs(pc0)
        self.emit("", out)
        self.emit("%s: // block 0x%04X%s, entry state: %s" % (label, pc0, " (run entry)" if is_entry else "",
                                                             st.describe()), out)
        seg = Seg()
        top = 0
        idx = 0
        self.last_mac = None  # ER-379: the MAC committed before this block was handed over at the block before's end
        # segment start: the budget check (and the overlap flag if a store may have hit a packet in flight)
        last, dyn = self.static_issues(pcs, st)
        lab = self.stub(st, seg.clone(), 0, pc0, "budget", first_of_run=is_entry)
        self.emit("    if (cyc + %du >= bud) goto %s;" % (last, lab), out)
        if st.xgk:
            lab2 = self.stub(st, seg.clone(), 0, pc0, "overlap")
            self.emit("    if (ovl) goto %s;" % lab2, out)
        ovl_pending = False
        branch_pc = None
        while idx < len(pcs):
            pc = pcs[idx]
            p = self.pairs[pc]
            ln = lower_name(p.lower, p.i_bit)
            self.delay_state = None
            if idx > 0:
                prev = self.pairs[pcs[idx - 1]]
                if prev.lo.pipeline == D.P_BRANCH and not prev.i_bit:
                    self.delay_state = ("branch", prev.pc, (prev.pc + 8 + D.imm11(prev.lower) * 8) & 0x3FFF)
                elif prev.e_bit:
                    self.delay_state = ("ebit",)
                self.boundary_checks(st, seg, top, pc, out, ovl_pending)
            elif self.debug_bail and not is_entry:
                lab = self.stub(st, seg.clone(), top, pc, "debug")
                self.emit("    if (vu1gen::debugBail(0x%04Xu, \"%s\")) goto %s;" % (pc, lab, lab), out)
            ovl_pending = False
            if ln == "XGKICK":
                # the packet's pre-scan at the boundary (data memory there equals the issue cycle's: no store
                # commits inside a stall) with the VI value the XGKICK will read
                viexpr = "s.vi[%d]" % D.VIS(p.lower)
                vis = D.VIS(p.lower)
                for e in st.q["vi"]:
                    if e and e.reg == vis and e.live:
                        viexpr = None
                if viexpr is None:
                    raise Refuse("0x%04X: XGKICK reads a VI still pending at its boundary" % pc)
                if st.xgk:
                    self.catch_up(top, out)
                lab = self.stub(st, seg.clone(), top, pc, "packet")
                self.emit("    if (!c.xgkickScan(static_cast<uint32_t>(static_cast<uint16_t>(%s)), nSrc, nTot)) goto %s;"
                          % (viexpr, lab), out)
                if st.xgk:
                    if st.nothing_pending(top):
                        # the second XGKICK waits for the first: the wait only moves the cycle (nothing pending)
                        rest, _ = self.static_issues(pcs[idx:], self.rebased(st, top))
                        lab = self.stub(st, seg.clone(), top, pc, "budget")
                        self.emit("    { uint64_t is = cyc + %du; if (xgAct) { const uint64_t f = xgIss + 2u * (xgTot / 16u) - 1u; "
                                  "if (f > is) { is = f; ++g_count.waits; g_count.waitCycles += f - (cyc + %du); } }"
                                  % (top, top), out)
                        self.emit("      if (is + %du >= bud) goto %s;" % (rest, lab), out)
                        self.emit("      if (xgAct) { xgAct = c.xgkickCycles(is - xg); xg = is; if (xgAct) ++g_count.internal; }", out)
                        if self.sink:  # ER-379: the base moves by a run-time amount here: write everything carried
                            upper = self.bookkeeping_at_exit(st, seg, out)
                            st.bk = {"upper": upper} if upper is not None else {}
                        else:
                            self.bookkeeping(seg, out)
                        self.emit("      seq += %du; cyc = is; }" % seg.nw, out)
                        st.normalise(top, seg.nw)
                        seg = Seg()
                        top = 0
                    else:
                        lab = self.stub(st, seg.clone(), top, pc, "wait")
                        self.emit("    if (xgAct) goto %s; // a wait with results pending: interpreted" % lab, out)
            issue, br = self.pair(p, st, seg, top, out)
            if idx == 0 and is_entry:
                self.emit("    s.vf[0][0] = 0.0f; s.vf[0][1] = 0.0f; s.vf[0][2] = 0.0f; s.vf[0][3] = 1.0f; s.vi[0] = 0;",
                          out)
            if br:
                branch_pc = pc
            ovl_pending = self.commit_at(st, issue + 1, out, at_top=True)
            top = issue + 1
            idx += 1
        self.delay_state = None

        # the block's end
        if kind == "end":
            e_pc = info
            if st.xgk:
                self.catch_up(top, out)
            self.mac_exit()
            self.bookkeeping_at_exit(st, seg, out)
            self.emit("    *B.branchBackupValid = %s;" % ("true" if st.backup else "false"), out)
            self.emit("    c.setCycle(cyc + %du);" % top, out)
            self.materialise(st, seg, top, out)
            self.emit("    *B.workingClip = wclip; *B.currentUpper = 0x%08Xu; *B.nextWriteSequence = seq + %du;"
                      % (seg.last_upper, seg.nw), out)
            self.emit(TightOnly(WRITE_BACK), out)  # ER-379: before flushPipelines commits into m_state
            self.emit("    c.flush();", out)
            self.emit("    *B.nextCommitCycle = ~0ull;", out)
            self.emit("    s.ebit = false; s.haltAfterDelaySlot = false; s.pc = 0x%04Xu;" % ((e_pc + 16) & 0x3FFF), out)
            self.emit("    ++g_count.ended;", out)
            self.emit("    return vu1rc::Exit::Ended;", out)
            self.report.append("block 0x%04X %s: %d pairs, %d cycles, ends the run (state at the end: %s)"
                               % (pc0, label, len(pcs), top, st.describe()))
            return
        nst = st.clone()
        self.mac_exit()
        self.mac_pending(st)
        if self.sink:
            # ER-379: write here only what the blocks before carried and this segment did not rewrite (their offsets
            # are still relative to this base); carry this segment's own bookkeeping to the next block, whose exits
            # write it unless it rewrites it first. In a loop the body rewrites the same entries every pass, so the
            # carried set is the same at the loop head each time and the loop writes nothing at its back edge.
            mine = self.seg_map(seg)
            stale = {k: v for k, v in st.bk.items() if k not in mine and k != "upper"}
            self.write_bk(stale, out)
            self.sink_stats["flushed"] += len(stale)
            self.sink_stats["carried"] += len(mine)
            nst.bk = mine
        else:
            self.bookkeeping(seg, out)
            self.emit("    *B.currentUpper = 0x%08Xu;" % seg.last_upper, out)
        nst.normalise(top, seg.nw)
        succ = []
        if kind == "branch":
            bp = self.pairs[branch_pc]
            tgt = (branch_pc + 8 + D.imm11(bp.lower) * 8) & 0x3FFF
            ln = lower_name(bp.lower, False)
            succ.append(("taken", tgt))
            if ln in COND_BRANCH:
                succ.append(("fall", branch_pc + 16))
        else:
            succ.append(("fall", info))
        self.emit("    cyc += %du; seq += %du;" % (top, seg.nw), out)
        descr = []
        for how, tpc in succ:
            lab, _new = self.label_for(tpc, nst)
            if lab is None:
                lab = self.stub(nst, Seg(), 0, tpc, "cap")
            if how == "taken":
                self.emit("    if (taken%04X) { s.branchTarget = 0x%04Xu; s.branchDelay = 0u; goto %s; }" % (branch_pc, tgt, lab), out)
            else:
                self.emit("    goto %s;" % lab, out)
            descr.append("%s 0x%04X -> %s" % (how, tpc, lab))
        if kind == "branch" and len(succ) == 1:
            pass
        self.report.append("block 0x%04X %s: %d pairs, %d cycles, %s; state out: %s"
                           % (pc0, label, len(pcs), top, ", ".join(descr), nst.describe()))

    def rebased(self, st, top):
        n = st.clone()
        n.normalise(top, 0)
        return n

    # -- the whole program -------------------------------------------------------------------------------------
    def generate(self):
        labels = {}
        for e in self.entries:
            lab, _ = self.label_for(e, St(), entry=True)
            labels[e] = lab
        while self.work:
            pc, st, label, is_entry = self.work.pop(0)
            self.block(pc, st, label, is_entry)
        return labels

    def tight_lines(self, lines, homes=True):
        """runTight's text of runT's lines (ER-378): the fast paths alone, with ps2_vu1_tight.h's copies.
        homes=False: ER-378's runTight exactly (the lines only runHomes has left out). homes=True: ER-379's runHomes:
        ER-379: the guest registers in locals (value homes): every s.vf / s.vi / s.acc / s.q / s.p / s.i / s.r / s.mac /
        s.clip / s.status of the body reads and writes a local, loaded from m_state after `VU1State &s` and written back
        at every exit that hands the state to other code (WRITE_BACK: each bail-out stub, the run end before c.flush());
        the entry stubs that return NotHandled have done nothing and write nothing."""
        if not homes:
            lines = [l for l in lines if not isinstance(l, TightOnly)]
        text = [t for t in (getattr(l, "tight", l) for l in lines) if t is not None]
        for old, new in TIGHT_HELPERS:
            text = [t.replace(old, new) for t in text]
        if not homes:
            return text
        # ER-379: MAC liveness (sink walk): dead MAC commits go; an FMAC computes MAC only where it can be read
        needed = set(self.mac_needed) | {self.mac_tags[t] for t in self.mac_live if self.mac_tags[t] is not None}
        resolved = []
        dropped = 0
        for t in text:
            m = re.search(r" //@C(\d+)@$", t)
            if m:
                if int(m[1]) not in self.mac_live:
                    dropped += 1
                    continue
                t = t[:m.start()]
            resolved.append(re.sub(r"@M(\d+)@", lambda mm: "true" if int(mm[1]) in needed else "false", t))
        text = resolved
        self.stats["mac"] = "MAC commits kept %d of %d, FMACs computing MAC %d of %d" % (
            len(self.mac_tags) - dropped, len(self.mac_tags), len(needed & set(range(self.mac_ids))), self.mac_ids)
        anchor = "    VU1State &s = *c.st;"
        assert text.count(anchor) == 1
        renamed = []
        for t in text:
            if t != anchor and t != WRITE_BACK:
                t = re.sub(r"\bs\.vf\[", "hvf[", t)
                t = re.sub(r"\bs\.vi\[", "hvi[", t)
                for field, local in HOME_FIELDS:
                    t = re.sub(r"\bs\.%s\b" % field, local, t)
            renamed.append(t)
        body = "\n".join(renamed)
        vfs = sorted(set(int(n) for n in re.findall(r"\bhvf\[(\d+)\]", body)))
        vis = sorted(set(int(n) for n in re.findall(r"\bhvi\[(\d+)\]", body)))
        scalars = [(f, l) for f, l in HOME_FIELDS if re.search(r"\b%s\b" % l, body)]
        load = ["    alignas(16) float hvf[32][4]; alignas(16) float hacc[4]; int32_t hvi[16];"
                " float hq, hp, hi; uint32_t hr, hmac, hclip, hstatus; // ER-379: value homes"]
        load += ["    std::memcpy(hvf[%d], s.vf[%d], 16);" % (n, n) for n in vfs]
        load += ["    hvi[%d] = s.vi[%d];" % (n, n) for n in vis]
        load += ["    %s = s.%s;" % (l, f) if f != "acc" else "    std::memcpy(hacc, s.acc, 16);" for f, l in scalars]
        back = ["    std::memcpy(s.vf[%d], hvf[%d], 16);" % (n, n) for n in vfs]
        back += ["    s.vi[%d] = hvi[%d];" % (n, n) for n in vis]
        back += ["    s.%s = %s;" % (f, l) if f != "acc" else "    std::memcpy(s.acc, hacc, 16);" for f, l in scalars]
        out = []
        for t in renamed:
            if t == WRITE_BACK:
                out.extend(back)
            else:
                out.append(t)
                if t == anchor:
                    out.extend(load)
        self.stats["homes"] = "VF %d, VI %d, %s" % (len(vfs), len(vis), " ".join(f for f, _l in scalars))
        return out

    def body_lines(self, labels):
        """The function body (from its opening brace to the blank line after it) of the walk done by generate()."""
        lines = []
        w = lines.append
        w("{")
        w("    if (c.dataSize != 0x4000u) // the translation assumes the VU1 data memory size (16 KiB)")
        w("        return vu1rc::Exit::NotHandled;")
        w("    VU1State &s = *c.st;")
        w("    uint8_t *const mem = c.data;")
        w("    const vu1rc::Ctx::Book B = c.book();")
        w("    const uint64_t bud = c.budgetEnd;")
        w("    uint64_t cyc = c.cycle();            // the current segment's base cycle")
        w("    uint64_t seq = *B.nextWriteSequence; // the write sequence at the segment's base")
        w("    uint32_t wclip = s.clip;             // m_workingClip (canonical entry: equal to clip)")
        w("    float vfq[16][4], accq[8][4], uv[4], lv[4], pvq[2];")
        w("    int32_t viq[8];")
        w("    uint32_t flm[8], fls[8], flx[8], flc[8], sta[8], stw[8][4];")
        w("    float qv = 0.0f;")
        w("    uint32_t qdi = 0u;")
        w("    int32_t bbv = 0;")
        w("    bool xgAct = false, ovl = false;")
        w("    uint64_t xg = 0u, xgIss = 0u;")
        w("    uint32_t xgSrc = 0u, xgTot = 0u, nSrc = 0u, nTot = 0u;")
        if self.taken_vars:
            w("    bool %s;" % ", ".join("taken%04X = false" % pc for pc in sorted(self.taken_vars)))
        if self.debug_bail:
            w("    vu1gen::debugRunStart();")
        w("    ++g_count.runs;")
        w("    switch (entryPc)")
        w("    {")
        for e, lab in sorted(labels.items()):
            w("    case 0x%04Xu: goto %s;" % (e, lab))
        w("    default: return vu1rc::Exit::NotHandled;")
        w("    }")
        lines.extend(self.out)
        w("")
        w("    // ---- bail-outs into the interpreter (cold) ----")
        lines.extend(self.stubs)
        w("}")
        w("")
        return lines

    def cpp_function(self, fn_name):
        """The whole translated program as C++: runT<kFast>, runTight and the function picking one."""
        labels = self.generate()
        lines = []
        w = lines.append
        # ER-260: one template, instantiated twice: kFast = false is ER-259's code op for op (every op through the
        # phase-1 helpers), kFast = true takes the vu1f fast paths; fn_name picks one per run (vu1rc::fastPaths()).
        w("template <bool kFast>")
        w("vu1rc::Exit %sT(vu1rc::Ctx &c, uint32_t entryPc)" % fn_name)
        body = self.body_lines(labels)
        lines.extend(l for l in body if not isinstance(l, TightOnly))
        # ER-378: runT<true>'s operations again, every helper inlined into the function (VU1T_FLATTEN, ps2_vu1_tight.h)
        lines.extend(["VU1T_FLATTEN vu1rc::Exit %sTight(vu1rc::Ctx &c, uint32_t entryPc)" % fn_name]
                     + self.tight_lines(body, homes=False))
        # ER-379: runHomes, the tight path from a walk of its own (Gen(sink=True): the bookkeeping carried to the exits,
        # MAC where it can be read) with the guest registers in locals (tight_lines); runT and runTight above are
        # ER-259's walk, unchanged. vu1rc::homesPath() (PS2X_VU1_HOMES) picks it over runTight.
        tg = Gen(self.base, self.code, self.entries, self.name, debug_bail=self.debug_bail, sink=True)
        tight = tg.tight_lines(tg.body_lines(tg.generate()))
        lines.extend(["VU1T_FLATTEN vu1rc::Exit %sHomes(vu1rc::Ctx &c, uint32_t entryPc)" % fn_name] + tight)
        self.stats["tight"] = ("%d specialisations, %d stubs, %d pairs emitted; value homes %s; bookkeeping entries carried "
                               "%d, written on an edge %d; %s" % (len(tg.specs), tg.nstub, tg.stats["pairs"], tg.stats["homes"],
                                                                   tg.sink_stats["carried"], tg.sink_stats["flushed"], tg.stats["mac"]))
        self.report.append("runTight's walk (ER-379): " + self.stats["tight"])
        self.report += ["    runTight " + r for r in tg.report]
        w("vu1rc::Exit %s(vu1rc::Ctx &c, uint32_t entryPc)" % fn_name)
        w("{")
        w("    if (vu1rc::tightPath())")
        w("        return vu1rc::homesPath() ? %sHomes(c, entryPc) : %sTight(c, entryPc);" % (fn_name, fn_name))
        w("    return vu1rc::fastPaths() ? %sT<true>(c, entryPc) : %sT<false>(c, entryPc);" % (fn_name, fn_name))
        w("}")
        self.stats["stubs"] = self.nstub
        self.stats["fast_ops"] = sum(1 for l in self.out if "if constexpr (kFast)" in l)  # emitted sites
        self.stats["specialisations"] = len(self.specs)
        return lines


REASONS = {"budget": 0, "packet": 1, "overlap": 2, "wait": 3, "cap": 4, "debug": 5}
REASON_NAMES = ["budget", "packet", "overlap", "wait", "cap", "debug"]
