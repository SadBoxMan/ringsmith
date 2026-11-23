"""ER-104: turn er104_sampler output into shares of host time per subsystem.

Usage: python -I er104_report.py <samples.txt> [--windows A-B] [--top N] [--leaf] [--grep TEXT]

Each sample (one stack of the GameThread) is put into one category: walking from the leaf outwards, the
first frame that matches a rule below decides. So a memcpy inside the GS backend counts as GS, a
recompiled function's call into PS2Memory::read32 counts as "EE memory access", and so on.
"""
import argparse
import collections
import re
import sys

# (category, regex on the frame name "module!symbol"), checked in this order for each frame, leaf first
RULES = [
    ('host wait', r'!(Nt|Zw)(WaitFor|Delay|RemoveIoCompletion|YieldExecution)|!SleepConditionVariable|!SwitchToThread|!Sleep(Ex)?$|WaitOnAddress|RtlpWaitOnCriticalSection|RtlAcquireSRWLock|_Mtx_lock|_Cnd_wait'),
    ('logging / console', r'basic_ostream|basic_streambuf|_Fputc|fwrite|fprintf|_fflush|WriteFile|WriteConsole|RuntimeLog|ps2_log|std::operator<<'),
    ('GS backend: pixel write', r'GSCpuBackend::WritePixel|GSInternal::|GSMem::'),
    ('GS backend: triangle', r'GSCpuBackend::DrawTriangle'),
    ('GS backend: sprite', r'GSCpuBackend::DrawSprite'),
    ('GS backend: line / point', r'GSCpuBackend::DrawLine|GSCpuBackend::DrawPoint'),
    ('GS backend: transfers', r'GSCpuBackend::(UploadImage|BeginTransfer|Perform|WriteVram|LoadClut|SnapshotVram)'),
    ('GS backend: other', r'GSCpuBackend::|GSRasterBackend'),
    ('GS frontend / GIF', r'\bGS::|GifArbiter|processGIF|submitGifPacket'),
    ('VU1 interpreter', r'VU1Interpreter|ps2_vu1|Vu1'),
    ('VIF1', r'[Vv]if1|VIF1'),
    ('DMA', r'PS2Memory::.*[Dd]ma|processDma|DMARegisters'),
    ('IOP', r'iop|Iop|IOP|ps2x::'),
    ('scheduler / checkpoint', r'EeScheduler|dispatchGuestBranch|GuestInvocation|checkpoint'),
    ('EE memory access', r'PS2Memory::|ps2_memory|Read(8|16|32|64|128)|Write(8|16|32|64|128)'),
    ('HLE stubs / syscalls', r'ps2_stubs::|ps2_syscalls::|Stubs|Syscall'),
    ('recompiled EE code', r'!func_[0-9A-Fa-f]{8}|!entry_[0-9a-f]+'),
    ('presenter / raylib / GL', r'raylib|rlgl|glfw|nvoglv|atio6|ig\w*icd|opengl|UploadFrame|BeginDrawing|EndDrawing'),
    ('C runtime (memcpy etc.)', r'!(memcpy|memset|memmove|memcmp)|ucrtbase|VCRUNTIME|msvcp'),
]
RULES = [(c, re.compile(r)) for c, r in RULES]


def classify(frames):
    for f in reversed(frames):  # leaf first
        for cat, rx in RULES:
            if rx.search(f):
                return cat
    return 'other: ' + (frames[-1] if frames else '?')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('path')
    ap.add_argument('--windows', default=None, help='A-B (inclusive), window numbers of 5 s each')
    ap.add_argument('--top', type=int, default=25)
    ap.add_argument('--leaf', action='store_true', help='also list the top leaf functions')
    ap.add_argument('--incl', action='store_true', help='also list inclusive shares of functions')
    ap.add_argument('--grep', default=None, help='list the top stacks that contain TEXT')
    ap.add_argument('--percat', action='store_true', help='category shares per window')
    a = ap.parse_args()

    lo, hi = (None, None)
    if a.windows:
        lo, hi = (int(x) for x in a.windows.split('-'))
    names, cpu, stacks, header, over = {}, collections.defaultdict(float), [], '', ''
    win_samples = collections.Counter()
    with open(a.path, encoding='utf-8', errors='replace') as fh:
        for line in fh:
            p = line.rstrip('\n').split('\t')
            if p[0] == 'H':
                header = line.strip()
            elif p[0] == 'T':
                names[p[1]] = p[2] if len(p) > 2 else ''
            elif p[0] == 'C':
                w = int(p[1])
                if lo is None or lo <= w <= hi:
                    cpu[p[2]] += float(p[3])
            elif p[0] == 'S':
                w = int(p[1])
                if lo is None or lo <= w <= hi:
                    stacks.append((w, p[2], int(p[3]), p[4].split(';')))
            elif p[0] == 'O':
                over = line.strip()
    print(header)
    print(over)
    nwin = (hi - lo + 1) if lo is not None else None
    print('CPU ms per thread in the selected windows' + (f' ({nwin} x 5 s)' if nwin else '') + ':')
    for tid, ms in sorted(cpu.items(), key=lambda kv: -kv[1])[:8]:
        print(f'  {tid:>6} {names.get(tid, ""):<16} {ms:10.0f} ms')
    total = sum(s[2] for s in stacks)
    if not total:
        print('no samples')
        return
    cats = collections.Counter()
    leaf = collections.Counter()
    incl = collections.Counter()
    percat = collections.defaultdict(collections.Counter)
    for w, tid, n, fr in stacks:
        c = classify(fr)
        cats[c] += n
        percat[w][c] += n
        leaf[fr[-1]] += n
        for f in set(fr):
            incl[f] += n
    print(f'\nGameThread samples: {total}\nCategory shares:')
    for c, n in cats.most_common(a.top):
        print(f'  {100.0 * n / total:6.2f}%  {n:7d}  {c}')
    if a.leaf:
        print('\nTop leaf functions:')
        for f, n in leaf.most_common(a.top):
            print(f'  {100.0 * n / total:6.2f}%  {f}')
    if a.incl:
        print('\nTop inclusive functions:')
        for f, n in incl.most_common(a.top):
            print(f'  {100.0 * n / total:6.2f}%  {f}')
    if a.percat:
        allc = [c for c, _ in cats.most_common(8)]
        print('\nPer window (% of that window\'s samples): ' + ' | '.join(f'{i}={c}' for i, c in enumerate(allc)))
        for w in sorted(percat):
            t = sum(percat[w].values())
            print(f'  w{w:03d} n={t:5d} ' + ' '.join(f'{100.0 * percat[w][c] / t:5.1f}' for c in allc))
    if a.grep:
        sel = collections.Counter()
        for w, tid, n, fr in stacks:
            if any(a.grep in f for f in fr):
                sel[';'.join(fr[-8:])] += n
        print(f'\nTop stacks containing {a.grep!r} (last 8 frames):')
        for s, n in sel.most_common(a.top):
            print(f'  {100.0 * n / total:6.2f}%  {s}')


if __name__ == '__main__':
    main()
