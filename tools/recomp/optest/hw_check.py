#!/usr/bin/env python3
# ER-169: compare opcode kernel dumps with the real-hardware answers in kernels.HW (ps2autotests' `.expected`
# files; docs/recomp_opcodes.md 7.6).
#   hw_check.py layout.json LABEL=dump.bin [LABEL=dump.bin ...] [--md out.md]
# Every kernel case whose opcode and leading inputs match a kernels.HW entry is checked: the rank 9 hw_* kernels,
# and the older kernels where their inputs happen to match (so the ER-037 dumps can be checked as well). Only the
# first output word is compared (fd, or C for the compares), as raw bits.
import json, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kernels import HW  # noqa: E402

SKIP = 0x50494B53


def main():
    opts = sys.argv[1:]
    md = opts[opts.index('--md') + 1] if '--md' in opts else None
    args = [a for a in opts if not a.startswith('--') and a != md]
    lay = json.load(open(args[0]))
    dumps = []
    for a in args[1:]:
        label, path = a.split('=', 1)
        dumps.append((label, open(path, 'rb').read()))
    table = {(m, tuple(i)): e for m, rows in HW.items() for i, e in rows}
    L = []
    w = L.append
    w('| Kernel | Case | Inputs | Hardware | ' + ' | '.join(lab for lab, _ in dumps) + ' |')
    w('|---|---|---|---|' + '---|' * len(dumps))
    tally = {lab: [0, 0, 0] for lab, _ in dumps}     # match, differ, not run
    for k in lay['kernels']:
        for ci, case in enumerate(k['cases']):
            for n in (2, 1):
                key = (k['opcode'], tuple(case[:n]))
                if key in table:
                    break
            else:
                continue
            exp = table[key]
            off = k['offset'] + ci * k['stride']
            cells = []
            for lab, d in dumps:
                if off + 4 > len(d) or struct.unpack_from('<I', d, k['offset'])[0] == SKIP:
                    cells.append('not run')
                    tally[lab][2] += 1
                    continue
                v = struct.unpack_from('<I', d, off)[0]
                ok = v == exp
                tally[lab][0 if ok else 1] += 1
                cells.append('%08X%s' % (v, '' if ok else ' **x**'))
            w('| %s | %d | %s | %08X | %s |' % (k['name'], ci, ', '.join('%08X' % x for x in key[1]), exp,
                                                ' | '.join(cells)))
    w('')
    for lab, (good, bad, nr) in tally.items():
        w('%s: %d match the hardware, %d differ, %d not run.' % (lab, good, bad, nr))
    text = '\n'.join(L) + '\n'
    if md:
        open(md, 'w', newline='\n', encoding='utf-8').write(text)
    sys.stdout.write(text)


if __name__ == '__main__':
    main()
