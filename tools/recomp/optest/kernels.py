# ER-037: the opcode kernel table for the PCSX2-vs-recomp harness (docs/recomp_opcodes.md 4.2 A, 4.4 item 1).
#
# Our own test code only: no game code or data. Each kernel is a short, fixed instruction sequence run once per
# input case. gen_optest.py wraps every kernel in a loop:
#   $8 = this case's input record (16-byte aligned, `in_words` 32-bit words, padded to a multiple of 4 words)
#   $9 = this case's output record (16-byte aligned, `out_words` words, padded to a multiple of 4 words)
# `code` may use $2, $3, $10-$15 (not $8 / $9 / $16, the loop registers; $17 / $22 belong to _start and the thread
# test), all FPRs and vf1-vf31, ACC, Q.
# Register numbers are written as numbers: ee-as 2.9-ee-991111 has no symbolic GPR names.
#
# Words in `cases` are raw 32-bit patterns (floats through F()); the compare reads every output as raw bits.

import struct

def F(x):
    """Raw bits of a Python float rounded to single precision (round to nearest; exact for the values below)."""
    return struct.unpack('<I', struct.pack('<f', x))[0]

# Edge patterns (docs/recomp_opcodes.md 4.2 A).
PZERO, NZERO = 0x00000000, 0x80000000
DEN_MIN, DEN_MAX, NDEN = 0x00000001, 0x007FFFFF, 0x80400000     # exponent 0 with a mantissa
NORM_MIN = 0x00800000
FMAX, NFMAX = 0x7F7FFFFF, 0xFF7FFFFF
E255, NE255 = 0x7F800000, 0xFF800000                            # exponent 255 (host +-inf; a number on the PS2)
E255M, NE255M = 0x7FFFFFFF, 0xFFFFFFFF                          # exponent 255 with a full mantissa (host NaN)
E255_1 = 0x7F800001
TWO31 = F(2.0 ** 31)                                            # 0x4F000000
TWO31_LO = 0x4EFFFFFF                                           # 2147483520.0, the largest float < 2^31


class Kernel:
    def __init__(self, name, rank, finding, opcode, code, in_names, out_names, cases, note=''):
        self.name, self.rank, self.finding, self.opcode = name, rank, finding, opcode
        self.code, self.in_names, self.out_names, self.cases, self.note = code, in_names, out_names, cases, note
        self.in_words = len(in_names)
        self.out_words = len(out_names)
        for c in cases:
            assert len(c) == self.in_words, (name, c)
            for w in c:
                assert 0 <= w <= 0xFFFFFFFF, (name, c)

    def stride(self, words):
        return ((words + 3) // 4) * 16


def lcg(seed):
    while True:
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        yield seed


def rand_floats(seed, n, emin=0x70, emax=0x8C, signs=True):
    """Deterministic ordinary floats (exponent field emin..emax, random mantissa and sign)."""
    g = lcg(seed)
    out = []
    for _ in range(n):
        e = emin + next(g) % (emax - emin + 1)
        m = ((next(g) << 8) ^ next(g)) & 0x7FFFFF
        s = (next(g) & 1) if signs else 0
        out.append((s << 31) | (e << 23) | m)
    return out


KERNELS = []

def K(*a, **k):
    KERNELS.append(Kernel(*a, **k))


# ---------------------------------------------------------------- rank 1: sqrt.s (F1), cvt.w.s (F2)
SENT9 = F(9.0)          # $f0 sentinel: the old bug took sqrt($f0) = 3.0
PREFILL = 0x5A5A5A5A    # destination prefill: shows an unwritten destination

SQRT_IN = [F(4.0), F(2.0), F(0.25), F(1.0), F(3.0), 0x3F800001, F(1e-10), F(12345.678),
           PZERO, NZERO, DEN_MIN, DEN_MAX, NDEN, NORM_MIN, F(-4.0), F(-2.0), NFMAX, FMAX,
           E255, NE255, E255M, NE255M]
K('sqrt_s', 1, 'F1', 'sqrt.s',
  ['lwc1 $f12, 0($8)', 'lwc1 $f0, 4($8)', 'lwc1 $f6, 8($8)',
   'sqrt.s $f6, $f12',
   'swc1 $f6, 0($9)', 'swc1 $f0, 4($9)', 'swc1 $f12, 8($9)'],
  ['ft', 'f0', 'fd0'], ['fd', 'f0', 'ft'],
  [[x, SENT9, PREFILL] for x in SQRT_IN],
  note='sqrt.s $f6, $f12 with $f0 = 9.0 (the old bug read $f0)')
K('sqrt_s_same', 1, 'F1', 'sqrt.s',
  ['lwc1 $f20, 0($8)', 'lwc1 $f0, 4($8)',
   'sqrt.s $f20, $f20',
   'swc1 $f20, 0($9)'],
  ['ft', 'f0'], ['fd'],
  [[x, SENT9] for x in SQRT_IN],
  note='sqrt.s $f20, $f20 (fd = ft)')

CVT_IN = [F(0.5), F(1.5), F(2.5), F(-0.5), F(-1.5), F(-2.5), F(0.49999997), F(0.99999994), F(-0.99999994),
          F(1.0), F(-1.0), F(12345.678), F(-12345.678), F(8388607.5), F(-8388607.5), F(16777216.0),
          PZERO, NZERO, DEN_MIN, NDEN, TWO31_LO, TWO31_LO | 0x80000000, TWO31, TWO31 | 0x80000000,
          0xCF000001, F(2.0 ** 32), F(1e20), F(-1e20), FMAX, NFMAX, E255, NE255, E255M, NE255M]
K('cvt_w_s', 1, 'F2', 'cvt.w.s',
  ['lwc1 $f2, 0($8)', 'lwc1 $f1, 4($8)',
   'cvt.w.s $f1, $f2',
   'swc1 $f1, 0($9)'],
  ['fs', 'fd0'], ['fd'],
  [[x, PREFILL] for x in CVT_IN])

# ---------------------------------------------------------------- rank 2: vf0 (F3) is in thread.s below (main + child)

# ---------------------------------------------------------------- rank 3: 128-bit alignment (F4)
# Source block of 32 bytes; each case gives a byte offset 0..15 added to an aligned base (register form) or used as
# the immediate (offset form). The stores write a known quadword into a 48-byte guard-filled window.
SRC_WORDS = [0x03020100, 0x07060504, 0x0B0A0908, 0x0F0E0D0C, 0x13121110, 0x17161514, 0x1B1A1918, 0x1F1E1D1C]
OFFS = [[o] for o in range(16)]
LOAD_SRC = ['lui $14, %hi(optest_src)', 'addiu $14, $14, %lo(optest_src)']
K('lq_reg', 3, 'F4', 'lq',
  LOAD_SRC + ['lw $12, 0($8)', 'addu $13, $14, $12', 'lq $11, 0($13)', 'sq $11, 0($9)'],
  ['off'], ['w0', 'w1', 'w2', 'w3'], OFFS, note='lq from base+off (register)')
K('lqc2_reg', 3, 'F4', 'lqc2',
  LOAD_SRC + ['lw $12, 0($8)', 'addu $13, $14, $12', 'lqc2 $vf1, 0($13)', 'sqc2 $vf1, 0($9)'],
  ['off'], ['w0', 'w1', 'w2', 'w3'], OFFS, note='lqc2 from base+off (register)')
# immediate-offset forms: one kernel per offset would bloat the table; offsets 0, 4, 8, 12 and 1, 7 are enough
for imm in (4, 7, 8, 13):
    K('lq_imm%d' % imm, 3, 'F4', 'lq',
      LOAD_SRC + ['lq $11, %d($14)' % imm, 'sq $11, 0($9)'], ['unused'], ['w0', 'w1', 'w2', 'w3'], [[0]],
      note='lq %d(aligned base)' % imm)
    K('lqc2_imm%d' % imm, 3, 'F4', 'lqc2',
      LOAD_SRC + ['lqc2 $vf2, %d($14)' % imm, 'sqc2 $vf2, 0($9)'], ['unused'], ['w0', 'w1', 'w2', 'w3'], [[0]],
      note='lqc2 %d(aligned base)' % imm)

GUARD = 0xA5A5A5A5
STORE_PRE = ['lui $15, 0xA5A5', 'ori $15, $15, 0xA5A5'] + ['sw $15, %d($9)' % (4 * i) for i in range(12)] + \
            ['lui $14, %hi(optest_src)', 'addiu $14, $14, %lo(optest_src)', 'lw $12, 0($8)',
             'addiu $13, $9, 16', 'addu $13, $13, $12']
K('sq_reg', 3, 'F4', 'sq',
  STORE_PRE + ['lq $11, 16($14)', 'sq $11, 0($13)'],
  ['off'], ['g%02d' % i for i in range(12)], OFFS, note='sq into a guard window at +16+off')
K('sqc2_reg', 3, 'F4', 'sqc2',
  STORE_PRE + ['lqc2 $vf3, 16($14)', 'sqc2 $vf3, 0($13)'],
  ['off'], ['g%02d' % i for i in range(12)], OFFS, note='sqc2 into a guard window at +16+off')

# ---------------------------------------------------------------- rank 4: VU0 FDIV (F5), VFTOI (F6)
def q4(*w):
    return list(w)

ONE, TWO, FOUR = F(1.0), F(2.0), F(4.0)
VDIV_CASES = [(ONE, TWO), (ONE, F(3.0)), (F(-7.5), F(2.5)), (ONE, PZERO), (F(-1.0), PZERO), (ONE, NZERO),
              (PZERO, PZERO), (NZERO, PZERO), (PZERO, F(5.0)), (DEN_MIN, ONE), (ONE, DEN_MAX), (F(-3.0), NDEN),
              (E255, ONE), (ONE, E255), (NE255M, TWO), (FMAX, NORM_MIN), (F(1e-30), F(1e30)), (F(1e30), F(1e-30))]
# vdiv Q, $vf1x, $vf2y ; the inputs are the x of vf1 and the y of vf2 (other lanes filler)
K('vdiv', 4, 'F5', 'vdiv',
  ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)', 'ctc2 $0, $vi16',
   'vdiv Q, $vf1x, $vf2y', 'vwaitq',
   'cfc2.i $11, $vi22', 'cfc2.i $12, $vi16', 'sw $11, 0($9)', 'sw $12, 4($9)'],
  ['fs.x', 'fs.y', 'fs.z', 'fs.w', 'ft.x', 'ft.y', 'ft.z', 'ft.w'], ['Q', 'status'],
  [[a, F(11.0), F(12.0), F(13.0), F(21.0), b, F(22.0), F(23.0)] for a, b in VDIV_CASES],
  note='vdiv Q, vf1x, vf2y; Q and the status register (vi16, cleared first)')
VSQRT_IN = [FOUR, TWO, F(0.25), F(3.0), PZERO, NZERO, F(-4.0), F(-2.0), DEN_MIN, NDEN, E255, NE255, E255M, FMAX]
K('vsqrt', 4, 'F5', 'vsqrt',
  ['lqc2 $vf2, 0($8)', 'ctc2 $0, $vi16',
   'vsqrt Q, $vf2z', 'vwaitq',
   'cfc2.i $11, $vi22', 'cfc2.i $12, $vi16', 'sw $11, 0($9)', 'sw $12, 4($9)'],
  ['ft.x', 'ft.y', 'ft.z', 'ft.w'], ['Q', 'status'],
  [[F(1.0), F(2.0), x, F(3.0)] for x in VSQRT_IN],
  note='vsqrt Q, vf2z')
VRSQRT_CASES = [(ONE, FOUR), (TWO, FOUR), (F(3.0), F(9.0)), (F(-1.0), FOUR), (ONE, PZERO), (ONE, NZERO),
                (PZERO, FOUR), (ONE, F(-4.0)), (TWO, F(-4.0)), (ONE, DEN_MIN), (DEN_MIN, ONE), (E255, ONE),
                (ONE, E255), (FMAX, F(0.25))]
K('vrsqrt', 4, 'F5', 'vrsqrt',
  ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)', 'ctc2 $0, $vi16',
   'vrsqrt Q, $vf1w, $vf2x', 'vwaitq',
   'cfc2.i $11, $vi22', 'cfc2.i $12, $vi16', 'sw $11, 0($9)', 'sw $12, 4($9)'],
  ['fs.x', 'fs.y', 'fs.z', 'fs.w', 'ft.x', 'ft.y', 'ft.z', 'ft.w'], ['Q', 'status'],
  [[F(1.5), F(2.5), F(3.5), a, b, F(5.0), F(6.0), F(7.0)] for a, b in VRSQRT_CASES],
  note='vrsqrt Q, vf1w, vf2x (fs = vf1.w; the game uses vf0.w = 1.0)')

FTOI_CASES = [
    q4(F(0.5), F(-0.5), F(1.5), F(-1.5)),
    q4(F(0.99999994), F(-0.99999994), F(12.3), F(-12.3)),
    q4(F(123456.7), F(-123456.7), F(8388607.5), F(-8388607.5)),
    q4(PZERO, NZERO, DEN_MIN, NDEN),
    q4(TWO31_LO, TWO31_LO | 0x80000000, TWO31, TWO31 | 0x80000000),
    q4(F(2.0 ** 32), F(-2.0 ** 32), F(1e20), F(-1e20)),
    q4(FMAX, NFMAX, E255, NE255),
    q4(E255M, NE255M, E255_1, F(1.0)),
    q4(F(134217727.0), F(-134217728.0), F(134217728.0), F(-134217736.0)),   # around 2^27 (vftoi4 overflow)
    q4(F(0.0625), F(-0.0625), F(0.03125), F(-0.09375)),                      # 1/16 steps (vftoi4)
]
for n in ('0', '4'):
    K('vftoi' + n, 4, 'F6', 'vftoi' + n,
      ['lqc2 $vf1, 0($8)', 'lqc2 $vf4, 16($8)',
       'vftoi%s.xyzw $vf4, $vf1' % n,
       'sqc2 $vf4, 0($9)'],
      ['x', 'y', 'z', 'w', 'd.x', 'd.y', 'd.z', 'd.w'], ['x', 'y', 'z', 'w'],
      [c + [PREFILL] * 4 for c in FTOI_CASES])

# ---------------------------------------------------------------- rank 5: FPU compares, vmaxx / vmini (F7)
CMP_CASES = [(ONE, TWO), (TWO, ONE), (ONE, ONE), (F(-1.0), F(-2.0)), (F(-2.0), F(-1.0)),
             (PZERO, NZERO), (NZERO, PZERO), (DEN_MIN, PZERO), (PZERO, DEN_MIN), (DEN_MIN, DEN_MAX),
             (NDEN, DEN_MIN), (NDEN, PZERO), (E255, ONE), (ONE, E255), (E255, E255_1), (E255_1, E255),
             (NE255, E255), (E255, NE255), (E255M, E255M), (NE255M, F(-1.0)), (FMAX, E255), (E255, FMAX),
             (NFMAX, NE255), (F(1e-38), DEN_MAX)]
for op in ('lt', 'le', 'eq'):
    K('c_%s_s' % op, 5, 'F7', 'c.%s.s' % op,
      ['lwc1 $f1, 0($8)', 'lwc1 $f2, 4($8)', 'or $11, $0, $0',
       'c.%s.s $f1, $f2' % op,
       'bc1f {L}c', 'nop', 'ori $11, $0, 1',
       '{L}c:', 'sw $11, 0($9)'],
      ['fs', 'ft'], ['C'], [list(c) for c in CMP_CASES],
      note='c.%s.s $f1, $f2; C read through bc1f (the game never reads FCR31)' % op)

VMAX_CASES = [
    q4(F(-1.0), F(1.0), NZERO, PZERO),
    q4(DEN_MIN, NDEN, F(-1e-30), F(1e-30)),
    q4(E255, NE255, E255M, NE255M),
    q4(FMAX, NFMAX, F(3.0), F(-3.0)),
]
VMAX_FT = [PZERO, NZERO, F(-2.0), F(2.0), E255, NE255, DEN_MIN]
K('vmaxx', 5, 'F7', 'vmaxx',
  ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)',
   'vmaxx.xyzw $vf3, $vf1, $vf2x',
   'sqc2 $vf3, 0($9)'],
  ['x', 'y', 'z', 'w', 'ft.x', 'ft.y', 'ft.z', 'ft.w'], ['x', 'y', 'z', 'w'],
  [c + [t, F(7.0), F(8.0), F(9.0)] for t in VMAX_FT for c in VMAX_CASES],
  note='vmaxx.xyzw vf3, vf1, vf2x (the game: max(v, vf0.x), a clamp at 0)')
K('vmini', 5, 'F7', 'vmini',
  ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)',
   'vmini.xyzw $vf3, $vf1, $vf2',
   'sqc2 $vf3, 0($9)'],
  ['x', 'y', 'z', 'w', 't.x', 't.y', 't.z', 't.w'], ['x', 'y', 'z', 'w'],
  [VMAX_CASES[i] + VMAX_CASES[j] for i in range(4) for j in range(4)],
  note='vmini.xyzw vf3, vf1, vf2')

# ---------------------------------------------------------------- rank 6: rounding (F8), range
def rnd_pairs(seed, n):
    a = rand_floats(seed, n)
    b = rand_floats(seed + 1, n)
    return [[x, y] for x, y in zip(a, b)]

RANGE_PAIRS = [[FMAX, FMAX], [NFMAX, FMAX], [F(1e30), F(1e30)], [F(1e-30), F(1e-30)], [ONE, PZERO],
               [F(-1.0), PZERO], [PZERO, PZERO], [E255, ONE], [ONE, E255], [E255M, ONE], [DEN_MAX, DEN_MAX],
               [NORM_MIN, F(0.5)], [ONE, F(3.0)], [F(1.0) , F(2.0 ** -24 * 3)], [F(-1.0), F(2.0 ** -24 * 3)],
               [F(16777216.0), F(1.0)]]
for op, mnem in (('add', 'add.s'), ('sub', 'sub.s'), ('mul', 'mul.s'), ('div', 'div.s')):
    K('%s_s' % op, 6, 'F8', mnem,
      ['lwc1 $f1, 0($8)', 'lwc1 $f2, 4($8)',
       '%s $f3, $f1, $f2' % mnem,
       'swc1 $f3, 0($9)'],
      ['fs', 'ft'], ['fd'], rnd_pairs(100 + len(op) + ord(op[0]), 24) + RANGE_PAIRS,
      note='%s $f3, $f1, $f2: 24 random ordinary pairs, then range / edge pairs' % mnem)

CVTS_IN = [16777217, 16777219, 33554435, 0x7FFFFFFF, 0x7FFFFFC1, 0x80000001, (-16777217) & 0xFFFFFFFF,
           (-33554435) & 0xFFFFFFFF, 0x80000000, 1, 0, 0xFFFFFFFF, 123456789, (-987654321) & 0xFFFFFFFF]
K('cvt_s_w', 6, 'F8', 'cvt.s.w',
  ['lwc1 $f2, 0($8)', 'cvt.s.w $f1, $f2', 'swc1 $f1, 0($9)'],
  ['ws'], ['fd'], [[x] for x in CVTS_IN], note='cvt.s.w above 2^24 (rounding)')


def rnd_quads(seed, n):
    a = rand_floats(seed, 4 * n)
    return [a[4 * i:4 * i + 4] for i in range(n)]

VU_RANGE = [q4(FMAX, NFMAX, F(1e30), F(-1e30)), q4(E255, NE255, DEN_MAX, NDEN)]
for op in ('vadd', 'vsub', 'vmul'):
    qa, qb = rnd_quads(300 + ord(op[1]), 12), rnd_quads(400 + ord(op[1]), 12)
    cases = [a + b for a, b in zip(qa, qb)] + [VU_RANGE[0] + VU_RANGE[0], VU_RANGE[1] + q4(ONE, ONE, ONE, ONE),
                                               VU_RANGE[0] + q4(F(2.0), F(2.0), F(-1e30), F(1e30))]
    K(op, 6, 'F8', op,
      ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)',
       '%s.xyzw $vf3, $vf1, $vf2' % op,
       'sqc2 $vf3, 0($9)'],
      ['a.x', 'a.y', 'a.z', 'a.w', 'b.x', 'b.y', 'b.z', 'b.w'], ['x', 'y', 'z', 'w'], cases,
      note='%s.xyzw vf3, vf1, vf2: 12 random quads, then range quads' % op)

# the game's matrix x vector chain (vmulax / vmadday / vmaddaz / vmaddw, 140-170 sites each)
mq = rnd_quads(500, 5 * 12)
K('vmatrix', 6, 'F8', 'vmulax+vmadday+vmaddaz+vmaddw',
  ['lqc2 $vf1, 0($8)', 'lqc2 $vf2, 16($8)', 'lqc2 $vf3, 32($8)', 'lqc2 $vf4, 48($8)', 'lqc2 $vf5, 64($8)',
   'vmulax.xyzw ACC, $vf1, $vf5x', 'vmadday.xyzw ACC, $vf2, $vf5y', 'vmaddaz.xyzw ACC, $vf3, $vf5z',
   'vmaddw.xyzw $vf6, $vf4, $vf5w',
   'sqc2 $vf6, 0($9)'],
  ['m%d.%s' % (r, c) for r in range(4) for c in 'xyzw'] + ['v.%s' % c for c in 'xyzw'], ['x', 'y', 'z', 'w'],
  [sum(mq[5 * i:5 * i + 5], []) for i in range(12)],
  note='rows vf1-vf4 times vf5 through ACC, as the game does')


# ---------------------------------------------------------------- rank 9: real-hardware answers (ER-169)
# HW: inputs -> the result a real PS2 gives, read by ER-169 (Tue 24 Nov 2026) from the real-hardware `.expected`
# files of ps2autotests (github.com/unknownbrackets/ps2autotests, tests/cpu/ee_fpu: arithmetic, muldiv, sqrt,
# convert, compare). A selection of the edge cases only (zero signs, exponent 0 and 255, overflow, x / 0, the cases
# that tell round-to-nearest from chop); the values are the hardware's, the selection and layout are ours.
# Only FPU opcodes the game uses (docs/recomp_opcodes.md 3.4). ps2autotests has no VU0 macro float tests (its
# tests/cpu/vu0_macro holds integer and transfer only), so vdiv / vsqrt / vrsqrt / vftoi / vmax / vmini and the VU0
# rounding have no hardware answer here.
# Each entry: (inputs, expected first output word). For c.*.s the expected word is C (1 / 0).
# hw_check.py compares any dump against this table: the hw_* kernels below and every other kernel whose opcode and
# leading inputs match an entry (so the ER-037 dumps can be checked too).
ONE_ = 0x3F800000
HW = {
    'add.s': [((PZERO, NZERO), PZERO), ((E255M, ONE_), E255M),
              ((NZERO, NZERO), NZERO), ((E255M, E255M), E255M), ((E255M, NE255M), PZERO),
              ((E255, E255), E255M), ((PZERO, E255), E255), ((E255_1, ONE_), E255_1), ((DEN_MIN, ONE_), ONE_),
              ((0x3FFFFFFF, ONE_), 0x403FFFFF), ((NE255M, ONE_), NE255M), ((0x00001337, 0xDEADBEEF), 0xDEADBEEF)],
    'sub.s': [((NZERO, PZERO), NZERO), ((E255M, ONE_), E255M),
              ((PZERO, PZERO), PZERO), ((NZERO, NZERO), PZERO), ((E255M, E255M), PZERO),
              ((E255M, NE255M), E255M), ((PZERO, E255), NE255), ((DEN_MIN, ONE_), 0xBF800000),
              ((0x3FFFFFFF, ONE_), 0x3F7FFFFE), ((ONE_, E255M), NE255M), ((0x00001337, 0xDEADBEEF), 0x5EADBEEF)],
    'mul.s': [((PZERO, NZERO), NZERO), ((E255M, ONE_), E255M),
              ((E255M, E255M), E255M), ((E255M, NE255M), NE255M), ((E255M, PZERO), PZERO),
              ((E255, E255), E255M), ((DEN_MIN, ONE_), PZERO), ((ONE_, DEN_MIN), PZERO), ((0x40400000, 0x40400000),
              0x41100000), ((0x3FFFFFFF, ONE_), 0x3FFFFFFF), ((ONE_, 0x3FFFFFFF), 0x3FFFFFFE),
              ((ONE_, E255M), 0x7FFFFFFE), ((ONE_, NE255M), 0xFFFFFFFE), ((E255_1, ONE_), E255_1),
              ((0x00001337, 0xDEADBEEF), NZERO)],
    'div.s': [((PZERO, PZERO), E255M), ((E255M, ONE_), E255M),
              ((PZERO, NZERO), NE255M), ((NZERO, PZERO), NE255M), ((NZERO, NZERO), E255M),
              ((ONE_, PZERO), E255M), ((E255M, PZERO), E255M), ((E255M, E255M), ONE_), ((E255M, NE255M), 0xBF800000),
              ((PZERO, E255), PZERO), ((ONE_, DEN_MIN), E255M), ((DEN_MIN, ONE_), PZERO),
              ((ONE_, 0x3FFFFFFF), 0x3F000001), ((ONE_, NE255M), NZERO), ((0x00001337, 0xDEADBEEF), NZERO)],
    'sqrt.s': [((PZERO,), PZERO), ((NZERO,), PZERO), ((E255M,), 0x5FB504F3), ((NE255M,), 0x5FB504F3),
               ((E255,), 0x5F800000), ((NE255,), 0x5F800000), ((E255_1,), 0x5F800000), ((DEN_MIN,), PZERO),
               ((0xBF800000,), ONE_), ((0x3FFFFFFF,), 0x3FB504F3), ((0x40400000,), 0x3FDDB3D7),
               ((0xDEADBEEF,), 0x4F152108), ((0x00001337,), PZERO)],
    'cvt.s.w': [((0x7FFFFFFF,), 0x4EFFFFFF), ((0x4EFFFFFF,), 0x4E9DFFFF), ((0x3FFFFFFF,), 0x4E7FFFFF),
                ((0x3FC147AE,), 0x4E7F051E), ((0xBFC147AE,), 0xCE807D70), ((0x80000000,), 0xCF000000),
                ((0xFFFFFFFF,), 0xBF800000), ((0x0000FFFF,), 0x477FFF00)],
    'cvt.w.s': [((0x3FBEB852,), 1), ((0x3FC147AE,), 1), ((0xBFC147AE,), 0xFFFFFFFF), ((0x4EFFFFFF,), 0x7FFFFF80),
                ((E255_1,), 0x7FFFFFFF), ((NE255M,), 0x80000000), ((0x00000005,), 0), ((0x3FFFFFFF,), 1)],
    'neg.s': [((PZERO,), NZERO), ((E255M,), NE255M), ((NE255,), E255), ((DEN_MIN,), 0x80000001),
              ((0x00001337,), 0x80001337)],
    'c.eq.s': [((PZERO, NZERO), 1), ((PZERO, DEN_MIN), 1), ((DEN_MIN, PZERO), 1), ((E255M, E255M), 1),
               ((E255M, NE255M), 0), ((E255, E255_1), 0), ((E255, E255), 1), ((NE255M, NE255M), 1),
               ((PZERO, E255M), 0)],
    'c.lt.s': [((PZERO, DEN_MIN), 0), ((DEN_MIN, PZERO), 0), ((NE255M, E255M), 1), ((PZERO, E255M), 1),
               ((E255, E255_1), 1), ((E255_1, E255), 0), ((E255M, E255M), 0), ((ONE_, E255_1), 1),
               ((ONE_, NE255M), 0), ((PZERO, NZERO), 0)],
    'c.le.s': [((DEN_MIN, PZERO), 1), ((PZERO, DEN_MIN), 1), ((E255M, E255M), 1), ((E255M, NE255M), 0),
               ((NE255M, E255M), 1), ((E255, E255_1), 1), ((E255_1, E255), 0), ((E255M, PZERO), 0),
               ((NZERO, PZERO), 1)],
}
HW_PREFILL = 0x00001337     # destination prefill, as ps2autotests does (shows an unwritten destination)

for mnem, rows in HW.items():
    kname = 'hw_' + mnem.replace('.', '_')
    if mnem.startswith('c.'):
        K(kname, 9, 'HW', mnem,
          ['lwc1 $f1, 0($8)', 'lwc1 $f2, 4($8)', 'or $11, $0, $0',
           '%s $f1, $f2' % mnem,
           'bc1f {L}c', 'nop', 'ori $11, $0, 1',
           '{L}c:', 'sw $11, 0($9)'],
          ['fs', 'ft'], ['C'], [list(i) for i, _ in rows],
          note='%s $f1, $f2 on the ER-169 hardware cases (ps2autotests)' % mnem)
    elif len(rows[0][0]) == 2:
        K(kname, 9, 'HW', mnem,
          ['lwc1 $f1, 0($8)', 'lwc1 $f2, 4($8)', 'lwc1 $f3, 8($8)',
           '%s $f3, $f1, $f2' % mnem,
           'swc1 $f3, 0($9)'],
          ['fs', 'ft', 'fd0'], ['fd'], [list(i) + [HW_PREFILL] for i, _ in rows],
          note='%s $f3, $f1, $f2 on the ER-169 hardware cases (ps2autotests)' % mnem)
    else:
        K(kname, 9, 'HW', mnem,
          ['lwc1 $f1, 0($8)', 'lwc1 $f3, 4($8)',
           '%s $f3, $f1' % mnem,
           'swc1 $f3, 0($9)'],
          ['fs', 'fd0'], ['fd'], [list(i) + [HW_PREFILL] for i, _ in rows],
          note='%s $f3, $f1 on the ER-169 hardware cases (ps2autotests)' % mnem)
