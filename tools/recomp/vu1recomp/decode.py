"""The VU1 interpreter's instruction-pair decode, transcribed (ER-259).

Source: game_build ps2xRuntime/src/lib/vu/ps2_vu1_core.cpp (PS2Recomp e563698 + local patches 1-22):
decodeUpperUsage, decodeLowerUsage, decodeInstructionPair, addVfRead / addVfWrite / vfReadLanes. The result has the
fields of vu1rc::UsageSummary / PairSummary (include/runtime/ps2_vu1_recomp.h), so the generated code can embed it and
vu1rc::registerProgram compares every pair with the interpreter's own decode (a mismatch refuses the program).
"""

FMAC_LATENCY = 4

# InstructionUsage::Pipeline (ps2_vu1.h)
P_NONE, P_FMAC, P_LSU, P_FDIV, P_EFU, P_IALU, P_BRANCH, P_XGKICK = range(8)


def lane(component):
    """dest / lane mask bit of a component (x = 8, y = 4, z = 2, w = 1)."""
    return 1 << (3 - component)


class Usage:
    """VU1Interpreter::InstructionUsage."""

    __slots__ = ("vf_read", "vf_write", "vi_read", "vi_write", "acc_read", "acc_write", "latency", "vf_latency",
                 "vi_latency", "pipeline", "wait_q", "wait_p", "reads_clip", "writes_clip", "delays_branch",
                 "reserved")

    def __init__(self):
        self.vf_read = []        # up to two [reg, lanes] (addVfRead keeps at most two registers)
        self.vf_write = [0, 0]   # [reg, lanes]
        self.vi_read = 0
        self.vi_write = 0
        self.acc_read = 0
        self.acc_write = 0
        self.latency = 0
        self.vf_latency = 0
        self.vi_latency = 0
        self.pipeline = P_NONE
        self.wait_q = False
        self.wait_p = False
        self.reads_clip = False
        self.writes_clip = False
        self.delays_branch = False
        self.reserved = False

    def add_read(self, reg, lanes):
        if lanes == 0:
            return
        for entry in self.vf_read:
            if entry[0] == reg:
                entry[1] |= lanes
                return
        if len(self.vf_read) < 2:
            self.vf_read.append([reg, lanes])

    def add_write(self, reg, lanes):
        if reg == 0 or lanes == 0:
            return
        if self.vf_write[0] == 0:
            self.vf_write = [reg, lanes]
        elif self.vf_write[0] == reg:
            self.vf_write[1] |= lanes

    def read_lanes(self, reg):
        for r, lanes in self.vf_read:
            if r == reg:
                return lanes
        return 0

    def flags(self):
        return ((1 if self.wait_q else 0) | (2 if self.wait_p else 0) | (4 if self.reads_clip else 0) |
                (8 if self.writes_clip else 0) | (16 if self.delays_branch else 0) | (32 if self.reserved else 0))

    def vf_lat(self):
        return self.vf_latency or self.latency

    def vi_lat(self):
        return self.vi_latency or self.latency


def DEST(i): return (i >> 21) & 0xF
def FT(i): return (i >> 16) & 0x1F
def FS(i): return (i >> 11) & 0x1F
def FD(i): return (i >> 6) & 0x1F
def VIT(i): return (i >> 16) & 0xF
def VIS(i): return (i >> 11) & 0xF
def VID(i): return (i >> 6) & 0xF


def imm11(i):
    v = i & 0x7FF
    return v - 0x800 if v & 0x400 else v


def upper_special(u):
    return (u & 3) | ((u >> 4) & 0x7C)


def lower_special(l):
    return (l & 3) | ((l >> 4) & 0x7C)


def decode_upper(upper):
    u = Usage()
    u.pipeline = P_FMAC
    u.latency = FMAC_LATENCY
    op = upper & 0x3F
    dest, fs, ft, fd = DEST(upper), FS(upper), FT(upper), FD(upper)
    if op <= 0x2F:
        u.add_read(fs, dest)
        u.add_write(fd, dest)
        if op <= 0x1B:
            u.add_read(ft, lane(op & 3))
        elif op >= 0x28:
            u.add_read(ft, 0xE if op == 0x2E else dest)
        if op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2D, 0x2E):
            u.acc_read = dest
        return u
    if op >= 0x3C:
        sp = upper_special(upper)
        writes_acc = (sp <= 0x0F or 0x18 <= sp <= 0x1C or sp == 0x1E or 0x20 <= sp <= 0x2A or 0x2C <= sp <= 0x2E)
        if writes_acc:
            u.add_read(fs, dest)
            if sp <= 0x1B:
                u.add_read(ft, lane(sp & 3))
            elif 0x28 <= sp <= 0x2E:
                u.add_read(ft, 0xE if sp == 0x2E else dest)
            u.acc_write = dest
            if 0x08 <= sp <= 0x0F or sp in (0x21, 0x23, 0x25, 0x27, 0x29, 0x2D):
                u.acc_read = dest
        elif 0x10 <= sp <= 0x17:
            u.add_read(fs, dest)
            u.add_write(ft, dest)
        elif sp == 0x1D:
            u.add_read(fs, dest)
            u.add_write(ft, dest)
        elif sp == 0x1F:
            u.add_read(fs, 0xE)
            u.add_read(ft, 0x1)
            u.writes_clip = True
        elif sp not in (0x2F, 0x30):
            u.reserved = True
        return u
    u.reserved = True
    return u


EFU_LATENCY = {0x70: 11, 0x71: 18, 0x72: 18, 0x77: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x7C: 54, 0x76: 12, 0x78: 12,
               0x7A: 12, 0x79: 29, 0x7D: 44}


def decode_lower(lower):
    u = Usage()
    if lower == 0 or lower == 0x8000033C:
        return u
    hi = (lower >> 25) & 0x7F
    vft, vfs = FT(lower), FS(lower)
    vit, vis, vid = VIT(lower), VIS(lower), VID(lower)
    dest = DEST(lower)

    def rvi(r):
        if r:
            u.vi_read |= 1 << r

    def wvi(r):
        if r:
            u.vi_write |= 1 << r

    if hi == 0x00:
        u.pipeline, u.latency = P_LSU, 4; rvi(vis); u.add_write(vft, dest); return u
    if hi == 0x01:
        u.pipeline, u.latency = P_LSU, 1; rvi(vit); u.add_read(vfs, dest); return u
    if hi == 0x04:
        u.pipeline, u.latency = P_LSU, 4; rvi(vis); wvi(vit); return u
    if hi == 0x05:
        u.pipeline, u.latency = P_LSU, 1; rvi(vis); rvi(vit); return u
    if hi in (0x08, 0x09):
        u.pipeline, u.latency = P_IALU, 1; u.delays_branch = True; rvi(vis); wvi(vit); return u
    if hi in (0x10, 0x12, 0x13):
        u.pipeline, u.latency = P_IALU, 1; u.reads_clip = True; wvi(1); return u
    if hi == 0x11:
        u.pipeline, u.latency = P_FMAC, FMAC_LATENCY; u.writes_clip = True; return u
    if hi in (0x14, 0x16, 0x17):
        u.pipeline, u.latency = P_IALU, 1; wvi(vit); return u
    if hi == 0x15:
        u.pipeline, u.latency = P_FMAC, FMAC_LATENCY; return u
    if hi in (0x18, 0x1A, 0x1B):
        u.pipeline, u.latency = P_IALU, 1; rvi(vis); wvi(vit); return u
    if hi == 0x1C:
        u.pipeline, u.latency = P_IALU, 1; u.reads_clip = True; wvi(vit); return u
    if hi == 0x20:
        u.pipeline = P_BRANCH; return u
    if hi == 0x21:
        u.pipeline, u.latency = P_BRANCH, 1; wvi(vit); return u
    if hi == 0x24:
        u.pipeline = P_BRANCH; rvi(vis); return u
    if hi == 0x25:
        u.pipeline, u.latency = P_BRANCH, 1; rvi(vis); wvi(vit); return u
    if hi in (0x28, 0x29):
        u.pipeline = P_BRANCH; rvi(vis); rvi(vit); return u
    if hi in (0x2C, 0x2D, 0x2E, 0x2F):
        u.pipeline = P_BRANCH; rvi(vis); return u
    if hi != 0x40:
        u.reserved = True
        return u

    direct = lower & 0x3F
    if direct in (0x30, 0x31, 0x34, 0x35):
        u.pipeline, u.latency = P_IALU, 1; u.delays_branch = True; rvi(vis); rvi(vit); wvi(vid); return u
    if direct == 0x32:
        u.pipeline, u.latency = P_IALU, 1; u.delays_branch = True; rvi(vis); wvi(vit); return u
    if direct < 0x3C:
        u.reserved = True
        return u

    sp = lower_special(lower)
    comp_s = lane((lower >> 21) & 3)
    comp_t = lane((lower >> 23) & 3)
    if sp in (0x30, 0x31):
        u.pipeline, u.latency = P_FMAC, 4; u.add_read(vfs, 0xF if sp == 0x31 else dest); u.add_write(vft, dest)
    elif sp in (0x34, 0x36):
        u.pipeline, u.latency, u.vi_latency = P_LSU, 4, 1; u.delays_branch = True
        rvi(vis); wvi(vis); u.add_write(vft, dest)
    elif sp in (0x35, 0x37):
        u.pipeline, u.latency = P_LSU, 1; u.delays_branch = True; rvi(vit); wvi(vit); u.add_read(vfs, dest)
    elif sp == 0x38:
        u.pipeline, u.latency = P_FDIV, 7; u.add_read(vfs, comp_s); u.add_read(vft, comp_t)
    elif sp == 0x39:
        u.pipeline, u.latency = P_FDIV, 7; u.add_read(vft, comp_t)
    elif sp == 0x3A:
        u.pipeline, u.latency = P_FDIV, 13; u.add_read(vfs, comp_s); u.add_read(vft, comp_t)
    elif sp == 0x3B:
        u.pipeline = P_FDIV; u.wait_q = True
    elif sp == 0x3C:
        u.pipeline, u.latency = P_IALU, 1; u.delays_branch = True; u.add_read(vfs, comp_s); wvi(vit)
    elif sp == 0x3D:
        u.pipeline, u.latency = P_FMAC, 4; rvi(vis); u.add_write(vft, dest)
    elif sp == 0x3E:
        u.pipeline, u.latency = P_LSU, 4; rvi(vis); wvi(vit)
    elif sp == 0x3F:
        u.pipeline, u.latency = P_LSU, 1; rvi(vis); rvi(vit)
    elif sp in (0x40, 0x41):
        u.pipeline, u.latency = P_FMAC, 4; u.add_write(vft, dest)
    elif sp in (0x42, 0x43):
        u.pipeline, u.latency = P_IALU, 1; u.add_read(vfs, comp_s)
    elif sp == 0x64:
        u.pipeline, u.latency = P_FMAC, 4; u.add_write(vft, dest)
    elif sp in (0x68, 0x69):
        u.pipeline, u.latency = P_IALU, 1; wvi(vit)
    elif sp == 0x6C:
        u.pipeline, u.latency = P_XGKICK, 2; rvi(vis)
    elif sp in EFU_LATENCY:
        u.pipeline, u.latency = P_EFU, EFU_LATENCY[sp]
        if 0x70 <= sp <= 0x73:
            u.add_read(vfs, 0xE)
        elif sp == 0x74:
            u.add_read(vfs, 0xC)
        elif sp == 0x75:
            u.add_read(vfs, 0xA)
        elif sp == 0x76:
            u.add_read(vfs, 0xF)
        else:
            u.add_read(vfs, comp_s)
    elif sp == 0x7B:
        u.pipeline = P_EFU; u.wait_p = True
    else:
        u.reserved = True
    return u


class Pair:
    """VU1Interpreter::DecodedInstructionPair plus the pc."""

    def __init__(self, pc, lower, upper):
        self.pc = pc
        self.lower = lower
        self.upper = upper
        self.i_bit = bool(upper & 0x80000000)
        self.e_bit = bool(upper & 0x40000000)
        self.m_bit = bool(upper & 0x20000000)
        self.d_bit = bool(upper & 0x10000000)
        self.t_bit = bool(upper & 0x08000000)
        self.up = decode_upper(upper)
        self.lo = Usage() if self.i_bit else decode_lower(lower)
        self.shadow_reg = 0
        self.suppressed_lower_vf = 0
        w = self.up.vf_write[0]
        if w != 0 and (self.lo.read_lanes(w) != 0 or self.lo.vf_write[0] == w):
            self.shadow_reg = w
            if self.lo.vf_write[0] == w:
                self.suppressed_lower_vf = w

    def bits(self):
        return ((1 if self.i_bit else 0) | (2 if self.e_bit else 0) | (4 if self.m_bit else 0) |
                (8 if self.d_bit else 0) | (16 if self.t_bit else 0))

    # The runLoop view of the pair's writes.
    def has_upper_write(self):
        return self.up.vf_write[0] != 0

    def has_lower_write(self):
        reg = self.lo.vf_write[0]
        return reg != 0 and self.suppressed_lower_vf != reg

    def has_distinct_lower_write(self):
        return self.has_lower_write() and (not self.has_upper_write() or self.lo.vf_write[0] != self.up.vf_write[0])

    def written_vi(self):
        for reg in range(1, 16):
            if self.lo.vi_write & (1 << reg):
                return reg
        return 0


def usage_summary_cpp(u):
    reads = list(u.vf_read) + [[0, 0]] * (2 - len(u.vf_read))
    return ("{{%d, %d}, {%d, %d}, %d, %d, %d, 0x%04X, 0x%04X, 0x%X, 0x%X, %d, %d, %d, %d, 0x%02X}" %
            (reads[0][0], reads[1][0], reads[0][1], reads[1][1], len(u.vf_read), u.vf_write[0], u.vf_write[1],
             u.vi_read, u.vi_write, u.acc_read, u.acc_write, u.latency, u.vf_latency, u.vi_latency, u.pipeline,
             u.flags()))


def pair_summary_cpp(p):
    return "{0x%08Xu, 0x%08Xu, %s, %s, 0x%02X, %d, %d}" % (
        p.lower, p.upper, usage_summary_cpp(p.lo), usage_summary_cpp(p.up), p.bits(), p.shadow_reg,
        p.suppressed_lower_vf)
