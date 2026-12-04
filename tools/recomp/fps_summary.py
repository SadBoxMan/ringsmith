"""ER-347: summarise the live frame counter's lines (patch 38, PS2X_FPS_LOG=1).

Reads a log (the game's stderr, or the <tag>_fps.txt that tools/recomp/run_live.ps1 keeps), prints every [fps] line
as a compact table (one row per second) and the median / min / max of each field. With --every N it prints one row
per N seconds (means) instead of every line.

Usage: python -I fps_summary.py <log> [--every N] [--from T] [--to T]
"""
import re
import statistics
import sys

FIELDS = ('frames', 'vb', 'latch', 'pres', 'game_ms', 'gs_ms')
LINE = re.compile(r'^\[fps\] t=([0-9.]+) ' + ' '.join(f'{f}=(-?[0-9.]+)' for f in FIELDS) + r'\s*$')


def main(argv):
    args = list(argv[1:])
    every, t_from, t_to = 1, None, None
    for flag in ('--every', '--from', '--to'):
        if flag in args:
            i = args.index(flag)
            val = float(args[i + 1])
            del args[i:i + 2]
            if flag == '--every':
                every = max(1, int(val))
            elif flag == '--from':
                t_from = val
            else:
                t_to = val
    if len(args) != 1:
        sys.exit(__doc__)
    rows = []
    with open(args[0], encoding='utf-8', errors='replace') as f:
        for line in f:
            m = LINE.match(line.strip())
            if not m:
                continue
            t = float(m.group(1))
            if (t_from is not None and t < t_from) or (t_to is not None and t > t_to):
                continue
            rows.append((t,) + tuple(float(x) for x in m.groups()[1:]))
    if not rows:
        print(f'no [fps] lines in {args[0]}')
        return
    print(f'{len(rows)} [fps] lines, t = {rows[0][0]:.1f} to {rows[-1][0]:.1f} s ({args[0]})')
    print('     t  frames      vb   latch    pres  game_ms  gs_ms')
    for i in range(0, len(rows), every):
        chunk = rows[i:i + every]
        vals = [statistics.fmean(r[k] for r in chunk) for k in range(1, len(FIELDS) + 1)]
        print(f'{chunk[-1][0]:6.1f} {vals[0]:7.1f} {vals[1]:7.1f} {vals[2]:7.1f} {vals[3]:7.1f} {vals[4]:8.0f} {vals[5]:6.0f}')
    print('median / min / max:')
    for k, name in enumerate(FIELDS, start=1):
        col = [r[k] for r in rows]
        print(f'  {name:8s} {statistics.median(col):7.1f} {min(col):7.1f} {max(col):7.1f}')


if __name__ == '__main__':
    main(sys.argv)
