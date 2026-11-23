#!/usr/bin/env python3
# ER-037: bitwise compare of opcode kernel result dumps (docs/recomp_opcodes.md 4.2 A, 4.4 item 4).
#   compare.py layout.json REF=ref.bin TEST=test.bin [OTHER=other.bin ...] [--md out.md] [--detail N]
# The first dump is the reference, the second the one under test (normally PCSX2 vs the recomp); further dumps are
# shown beside them. Every output word is compared as raw bits. Output names starting with '~' (thread ids,
# syscall results) are shown but not compared; 'status' words (VU0 status flags) are compared separately.
import json, math, struct, sys

FLAG_NAMES = {'status'}
INT_INPUTS = {'ws', 'off', 'unused'}   # inputs that are integers, not floats
SKIP = 0x50494B53


def fval(w):
    e = (w >> 23) & 0xFF
    if e == 0xFF or e == 0:
        # the PS2 reads exponent 255 as a number and exponent 0 as zero; show the bits and the PS2 reading
        m = (w & 0x7FFFFF) | (0x800000 if e else 0)
        if e == 0:
            return ('-' if w >> 31 else '+') + ('0' if not (w & 0x7FFFFF) else '0(den)')
        v = (1 + (w & 0x7FFFFF) / 2.0 ** 23) * 2.0 ** 128
        return ('-' if w >> 31 else '') + '%.6g(e255)' % v
    return '%.9g' % struct.unpack('<f', struct.pack('<I', w))[0]


def is_edge(x):
    e = (x >> 23) & 0xFF
    return e == 0xFF or (e == 0 and (x & 0x7FFFFF) != 0)


def classify(r, t, case, name):
    """One word for why reference r and test t differ (raw bits), for the summary column."""
    if name in ('C',):
        if any(((x >> 23) & 0xFF) == 0 and x & 0x7FFFFF for x in case):
            return 'denormal operand'
        if any(((x >> 23) & 0xFF) == 0xFF for x in case):
            return 'e255 operand'
        return 'compare'
    ar, at = r & 0x7FFFFFFF, t & 0x7FFFFFFF
    if any(is_edge(x) for x in case):
        return 'edge operand (den / e255)'
    if (r ^ t) >> 31 == 0 and ar == 0x7F7FFFFF and at == 0x7FFFFFFF:
        return 'max 7FFFFFFF vs 7F7FFFFF'
    if at == 0x7F800000 and ar == 0x7F7FFFFF:
        return 'host inf vs max'
    if at == 0 and ar == 0x7F7FFFFF:
        return '0 vs max (x/0)'
    if r in (0x7FFFFFFF, 0x80000000) and t in (0x7FFFFFFF, 0x80000000):
        return 'int saturation'
    if ar == 0 and at == 0:
        return 'sign of zero'
    if ((r ^ t) >> 31) == 0 and abs(ar - at) == 1:
        return 'last bit'
    if ((r ^ t) >> 31) == 0 and abs(ar - at) <= 4 and ((r >> 23) & 0xFF) not in (0, 0xFF):
        return '2-4 ulp'
    return 'other'


def load(path, lay):
    d = open(path, 'rb').read()
    hdr = struct.unpack_from('<5I', d, 0) if len(d) >= 20 else (0,) * 5
    ok = hdr[0] == lay['magic'] and hdr[4] == lay['hash']
    return d, hdr, ok


def words(d, off, n):
    if off + 4 * n > len(d):
        return None
    return list(struct.unpack_from('<%dI' % n, d, off))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    opts = sys.argv[1:]
    md = opts[opts.index('--md') + 1] if '--md' in opts else None
    if md in args:
        args.remove(md)
    ndet = int(opts[opts.index('--detail') + 1]) if '--detail' in opts else 400
    if str(ndet) in args:
        args.remove(str(ndet))
    lay = json.load(open(args[0]))
    srcs = []
    for a in args[1:]:
        label, path = a.split('=', 1)
        d, hdr, ok = load(path, lay)
        srcs.append((label, d, hdr, ok))
    L = []
    w = L.append
    w('Dumps (layout hash %08X):' % lay['hash'])
    w('')
    w('| Label | Header ok | State | Progress |')
    w('|---|---|---|---|')
    for label, d, hdr, ok in srcs:
        w('| %s | %s | %s | 0x%X |' % (label, 'yes' if ok else 'NO', 'DONE' if hdr[1] == lay['done'] else '0x%08X' % hdr[1],
                                      hdr[2]))
    w('')
    ref, test = srcs[0][0], srcs[1][0]
    summary, detail = [], []
    tot = {'cases': 0, 'fail': 0, 'flag': 0}
    for k in lay['kernels']:
        n_out = len(k['out_names'])
        fails, flagfails, missing = [], [], 0
        cats = {}
        cross = {lab: 0 for lab, *_ in srcs[2:]}
        skipped = {lab for lab, d, hdr, ok in srcs if words(d, k['offset'], 1) == [SKIP]}
        for ci, case in enumerate(k['cases']):
            off = k['offset'] + ci * k['stride']
            vals = [(lab, words(d, off, n_out)) for lab, d, hdr, ok in srcs]
            if any(v is None or (n_out and v[0] == SKIP) for lab, v in vals[:2]):
                missing += 1
                continue
            r, t = vals[0][1], vals[1][1]
            vdiff = [i for i, nm in enumerate(k['out_names']) if not nm.startswith('~') and nm not in FLAG_NAMES
                     and r[i] != t[i]]
            fdiff = [i for i, nm in enumerate(k['out_names']) if nm in FLAG_NAMES and r[i] != t[i]]
            for lab, v in vals[2:]:
                if lab in skipped:
                    continue
                if any(v[i] != r[i] for i, nm in enumerate(k['out_names']) if not nm.startswith('~')):
                    cross[lab] += 1
            for i in vdiff:
                fin = [x for nm, x in zip(k['in_names'], case) if nm not in INT_INPUTS]
                c = classify(r[i], t[i], fin, k['out_names'][i])
                cats[c] = cats.get(c, 0) + 1
            if vdiff:
                fails.append((ci, case, vals, vdiff))
            elif fdiff:
                flagfails.append((ci, case, vals, fdiff))
        nc = len(k['cases'])
        tot['cases'] += nc
        tot['fail'] += len(fails)
        tot['flag'] += len(flagfails)
        res = 'PASS' if not fails and not missing else ('FAIL' if fails else 'NOT RUN')
        if res == 'PASS' and flagfails:
            res = 'PASS (flags differ)'
        crs = ', '.join('%s %s' % (lab, 'not run' if lab in skipped else c) for lab, c in cross.items())
        cat = ', '.join('%s %d' % (c, n) for c, n in sorted(cats.items(), key=lambda x: -x[1]))
        summary.append('| %s | %d | %s | `%s` | %d | %d | %d | %d | %s | %s | %s |'
                       % (k['name'], k['rank'], k['finding'], k['opcode'], nc, nc - len(fails) - missing, len(fails),
                          len(flagfails), crs or '-', res, cat or '-'))
        for kind, lst in (('values', fails), ('flags only', flagfails)):
            for ci, case, vals, diff in lst:
                ins = ', '.join('%s=%08X (%s)' % (nm, x, fval(x)) for nm, x in zip(k['in_names'], case)
                                if nm != 'unused')
                outs = []
                for i in diff:
                    outs.append('%s: ' % k['out_names'][i] + ', '.join('%s %08X (%s)' % (lab, v[i], fval(v[i]))
                                                                       for lab, v in vals))
                detail.append((k['name'], ci, kind, ins, outs))
    w('| Kernel | Rank | Finding | Opcode | Cases | Pass | Fail | Flags only | Other dumps differing from %s | Result '
      '| Differing words by kind |' % ref)
    w('|---|---|---|---|---|---|---|---|---|---|---|')
    L.extend(summary)
    w('')
    w('Reference %s, under test %s: %d cases, %d fail on values, %d differ only in VU0 status flags.'
      % (ref, test, tot['cases'], tot['fail'], tot['flag']))
    w('')
    w('Differences (first %d):' % ndet)
    w('')
    for name, ci, kind, ins, outs in detail[:ndet]:
        w('- `%s` case %d (%s): %s' % (name, ci, kind, ins))
        for o in outs:
            w('  - %s' % o)
    text = '\n'.join(L) + '\n'
    if md:
        open(md, 'w', newline='\n', encoding='utf-8').write(text)
    sys.stdout.write(text)


if __name__ == '__main__':
    main()
