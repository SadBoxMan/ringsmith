# ER-008: turn the ps2_analyzer TOML into the two PS2Recomp configs used by the spike:
#   cfg_heur.toml  - analyzer's own JAL-scan function boundaries
#   cfg_split.toml - our split's 3,606 functions as the "Ghidra map" CSV (tools/recomp/syms_to_csv.py)
# Inputs and outputs live outside the repo (they name game addresses and point at game files).
# Usage: python -I make_configs.py <analyzer.toml> <work_dir> <split_functions.csv>
import pathlib, sys

# ER-043: libmpeg entry points the analyzer's symbol database does not name, bound here to the runtime's
# existing HLE handlers (names are our reading of the code, Unconfirmed; docs/recomp_spike.md section 10).
# Left as recompiled guest code they read libmpeg's private state (*(mp+0x40)), which the HLE MPEG path
# never writes, so the movie player never sees the end of the stream.
EXTRA_STUBS = [
    'sceMpegIsEnd@0x001DBC30',           # lw v1,0x40(a0); lw v0,0(v1): returns sys[0]
    'sceMpegIsRefBuffEmpty@0x001DBC40',  # lw v1,0x40(a0); lw v0,4(v1); sltiu v0,v0,1: returns sys[1] == 0
    # ER-384: the SDK's IOP heap free. The analyzer bound init and alloc (0x001D3278, 0x001D3308) but not this one;
    # the shipped code tests a "heap ready" flag that only the shipped init sets, so it returned at once and no IOP
    # memory was ever freed (docs/sound_design.md 3.3, docs/recomp_spike.md section 67). PS2X_IOP_FREE=0: as before.
    'sceSifFreeIopHeap@0x001D3378',
]

# ER-074: analyzer stubs left out, so the shipped code is recompiled instead (as shipped first). The runtime's
# HLE sceVu0Normalize takes a 4-component length and scales w too (and returns 0 below 1e-6); the shipped
# 0x001D73D0 normalises xyz by the xyz length and writes w = 0 (lqc2, vmul.xyz, vaddy.x, vaddz.x, vsqrt, vdiv,
# vsub vf6=0, vmulq.xyz, sqc2; our reading of the encodings, docs/recomp_spike.md section 13). The game calls it
# from 20+ sites. Until ER-074 it had no function boundary at all (a data-labelled block, syms_to_csv.py), so
# this binding was never used.
#
# ER-103 (libvu0 HLE audit, docs/recomp_spike.md section 15): every analyzer binding in 0x001D7310-0x001D7FF0
# compared with the shipped code. These differ from it beyond rounding and are recompiled from the shipped code
# (analyzer names, Unconfirmed; the game's own direct calls in brackets):
DROP_STUBS = [
    'sceVu0Normalize@0x001D73D0',          # (38) see above
    'sceVu0MulMatrix@0x001D7340',          # (5) shipped out = a2 . a1 (each row of a2 times a1); HLE out = a1 . a2
    'sceVu0InnerProduct@0x001D73A8',       # (0) shipped xyz dot product; HLE adds w * w
    'sceVu0CameraMatrix@0x001D7940',       # (0) shipped normalises xyz and zeroes w (via 0x001D73D0); HLE 4-component
    'sceVu0NormalLightMatrix@0x001D79F0',  # (0) same 4-component normalise; HLE also leaves -w terms in row 3
    'sceVu0RotTransPersN@0x001D7DB0',      # (0) shipped: flag 0 = vftoi4 on all four, flag != 0 = vftoi0 on zw;
    'sceVu0RotTransPers@0x001D7E08',       # (0)   the HLE has the flag the other way round
    '_sceVu0ecossin@0x001D7658',           # (0, called by the RotMatrix family) register helper: angle in vf6.x,
                                           #   returns vf4 = (sin, cos, 0, 0), vf5 = 0; HLE reads $f12, writes *$a0
    'sceVu0RotMatrixZ@0x001D76D0',         # (23) same matrices as the HLE, but sin / cos come from the shipped
    'sceVu0RotMatrixX@0x001D7778',         # (25)   9th-order sine series on pi/2 -+ angle and sqrt(1 - sin^2), valid
    'sceVu0RotMatrixY@0x001D7820',         # (27)   for |angle| <= pi; the HLE uses std::cos / std::sin
    'sceVu0RotMatrix@0x001D78C8',          # (0) Z, then Y, then X through the three above
    # ER-384: "remote libsd", through which the movie player sets volumes, starts its sound and asks for the play
    # position. The HLE drops the volumes and invents the position; the shipped code calls the disc's own SDRDRV /
    # LIBSD on the IOP (docs/recomp_spike.md section 67). The HLE stays reachable at run time (PS2X_SPU2=0).
    'sceSdRemoteInit@0x001E2788',
    'sceSdTransToIOP@0x001E2850',
    'sceSdRemote@0x001E28D0',
]
# The three clip functions (sceVu0ClipScreen / ClipScreen3 / ClipAll) also differ, but their shipped code reads
# the VU0 sticky status flags, which PS2Recomp's macro-mode vsub never sets; they stay bound to handlers rewritten
# to the shipped logic in the local patch er103_libvu0_vf0.patch.

src, work, csv = sys.argv[1], pathlib.Path(sys.argv[2]), sys.argv[3]
t = open(src, encoding='utf-8').read()
out_line = next(l for l in t.splitlines() if l.startswith('output = '))
w = work.as_posix().rstrip('/')
t = t.replace(out_line, f'output = "{w}/out_heur/"')
t = t.replace('single_file_output = false', 'single_file_output = false\noutput_worker_threads = 4', 1)
missing = [s for s in EXTRA_STUBS if f'"{s}"' not in t]
if missing:
    assert t.count('stubs = [\n') == 1, 'stubs list not found'
    t = t.replace('stubs = [\n', 'stubs = [\n' + ''.join(f'  "{s}",\n' for s in missing), 1)
for s in DROP_STUBS:
    line = f'  "{s}",\n'
    if line in t:
        assert t.count(line) == 1, f'{s} listed twice'
        t = t.replace(line, '', 1)
(work / 'cfg_heur.toml').write_text(t, encoding='utf-8', newline='\n')
t2 = t.replace('out_heur/', 'out_split/').replace('ghidra_output = ""', f'ghidra_output = "{pathlib.Path(csv).as_posix()}"')
(work / 'cfg_split.toml').write_text(t2, encoding='utf-8', newline='\n')
print('wrote', work / 'cfg_heur.toml', 'and', work / 'cfg_split.toml', '; extra stubs added:', len(missing))
