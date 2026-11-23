"""ER-104: game frame rate from the temporary [ER104] stats lines (stderr of a run with PS2X_ER104_STATS=1).

Usage: python -I er104_fps.py <stderr.txt> [--from T] [--to T] [--vu1]

One line per 60 guest VBlanks (about 1 s). The frame rate is the number of DISPFB1 changes seen at VBlanks
(the game flips its display buffer once per finished frame). With PS2X_ER104_FAST=alt the speed-up switch flips
every 1200 VBlanks; the line printed at a flip (vb % 1200 == 0) covers the old mode but prints the new one, so
those lines are dropped. --vu1 keeps only lines with VU1 work (3D scenes).
"""
import argparse
import collections
import re
import statistics

ap = argparse.ArgumentParser()
ap.add_argument('path')
ap.add_argument('--from', dest='t0', type=float, default=0.0)
ap.add_argument('--to', dest='t1', type=float, default=1e9)
ap.add_argument('--vu1', action='store_true')
a = ap.parse_args()

rows = collections.defaultdict(list)
for line in open(a.path, encoding='utf-8', errors='replace'):
    if not line.startswith('[ER104]'):
        continue
    kv = dict(re.findall(r'(\w+)=([0-9.]+)', line))
    t, vb = float(kv['t']), int(kv['vb'])
    if not (a.t0 <= t <= a.t1) or vb % 1200 == 0:
        continue
    if a.vu1 and int(kv['vu1']) == 0:
        continue
    rows[kv.get('fast', '-')].append((t, float(kv['dispfb']) / float(kv['dt']), float(kv['vu1']), float(kv['px']), float(kv['prims'])))

for mode, r in sorted(rows.items()):
    fps = [x[1] for x in r]
    print(f'fast={mode}: {len(r)} s, game frames/s mean {statistics.mean(fps):.2f} median {statistics.median(fps):.1f} '
          f'min {min(fps):.1f} max {max(fps):.1f}; per frame: vu1 runs {sum(x[2] for x in r) / max(1, sum(x[1] for x in r)):.0f}, '
          f'prims {sum(x[4] for x in r) / max(1, sum(x[1] for x in r)):.0f}, pixels {sum(x[3] for x in r) / max(1, sum(x[1] for x in r)):.0f}')
