"""ER-177: compare two ER-142 GS captures (.er142gs, format v1) and name the first difference.

Usage (python -I er177_gs_diff.py ...):
  info    FILE                      header, op counts per kind, self-checks (stream walk, end-VRAM SHA-256)
  diff    A B [options]             first differing start state / op record (with the GIF tag, register and
                                    value inside a GIF packet) / VRAM region, A value against B value
  summary A B [A2 B2 ...] [options] one line per pair and, with --frames, one line per game frame of each pair
          --dirs DIR_A DIR_B        ... or every file name present in both folders, paired by name
  mutate  SRC DST --op N --byte K [--xor V]   copy SRC to DST with byte K of op record N's payload XORed with V
          SRC DST --vram end|start --addr X [--xor V]   ... or one byte of the end / start local memory
                                    (for testing this tool only; DST is game data too: keep it out of git)
  selftest                          ER-232: check the field-by-field backend-state compare on made-up captures

diff / summary options:
  --ignore LIST   comma list of: mxcsr (Mxcsr records), priv (Priv records), ticks (VBlank ticks: header start
                  tick, privileged vsyncTick, Latch ticks), start (start state blobs and start local memory),
                  vram (end local memory). Ignored records are dropped from both streams before they are paired.
  --max N         diff: list up to N differing ops / VRAM regions (default 8)
  --frames        summary: also one line per frame (frames split at the Priv records that change DISPFB1)
  --raw-state     compare the backend-state blob byte for byte, struct padding included (the v1 behaviour,
                  kept for one release). Default (ER-232): field by field; padding bytes are counted, not reported
                  as a difference

Exit status: 0 = no difference (after --ignore), 1 = a difference, 2 = file or usage error.
Format: tools/recomp/ER-142_gs_capture.md "File format, version 1"; this tool: tools/recomp/ER-177_gs_diff.md.
"""
import argparse
import hashlib
import os
import shutil
import struct
import sys
import tempfile

MAGIC = b'ER142GSC'
VERSION = 1

# er142::Op (include/runtime/gs/er142_gs_capture.h)
KINDS = {
    1: 'GifPacket', 2: 'NativePackedGif', 3: 'UploadImageNative', 4: 'WriteRegister', 5: 'ResetBackend',
    6: 'Reset', 7: 'Latch', 8: 'ClearFbContext', 9: 'ClearActiveFb', 10: 'ConsumeLocalToHost', 11: 'WriteVram',
    12: 'Priv', 13: 'Mxcsr',
}
KIND_ID = {v.lower(): k for k, v in KINDS.items()}

# GSRegId (include/runtime/gs/gs_types.h)
GS_REGS = {
    0x00: 'PRIM', 0x01: 'RGBAQ', 0x02: 'ST', 0x03: 'UV', 0x04: 'XYZF2', 0x05: 'XYZ2', 0x06: 'TEX0_1',
    0x07: 'TEX0_2', 0x08: 'CLAMP_1', 0x09: 'CLAMP_2', 0x0A: 'FOG', 0x0C: 'XYZF3', 0x0D: 'XYZ3', 0x0F: 'AD',
    0x14: 'TEX1_1', 0x15: 'TEX1_2', 0x16: 'TEX2_1', 0x17: 'TEX2_2', 0x18: 'XYOFFSET_1', 0x19: 'XYOFFSET_2',
    0x1A: 'PRMODECONT', 0x1B: 'PRMODE', 0x1C: 'TEXCLUT', 0x22: 'SCANMSK', 0x34: 'MIPTBP1_1', 0x35: 'MIPTBP1_2',
    0x36: 'MIPTBP2_1', 0x37: 'MIPTBP2_2', 0x3B: 'TEXA', 0x3D: 'FOGCOL', 0x3F: 'TEXFLUSH', 0x40: 'SCISSOR_1',
    0x41: 'SCISSOR_2', 0x42: 'ALPHA_1', 0x43: 'ALPHA_2', 0x44: 'DIMX', 0x45: 'DTHE', 0x46: 'COLCLAMP',
    0x47: 'TEST_1', 0x48: 'TEST_2', 0x49: 'PABE', 0x4A: 'FBA_1', 0x4B: 'FBA_2', 0x4C: 'FRAME_1', 0x4D: 'FRAME_2',
    0x4E: 'ZBUF_1', 0x4F: 'ZBUF_2', 0x50: 'BITBLTBUF', 0x51: 'TRXPOS', 0x52: 'TRXREG', 0x53: 'TRXDIR',
    0x54: 'HWREG', 0x60: 'SIGNAL', 0x61: 'FINISH', 0x62: 'LABEL',
}

PRIV_NAMES = ['pmode', 'smode1', 'smode2', 'srfsh', 'synch1', 'synch2', 'syncv', 'dispfb1', 'display1', 'dispfb2',
              'display2', 'extbuf', 'extdata', 'extwrite', 'bgcolor', 'csr', 'vsyncTick', 'imr', 'busdir', 'siglblid']
PRIV_TICK = 16
PRIV_REC_NAMES = ['pmode', 'smode2', 'dispfb1', 'display1', 'dispfb2', 'display2', 'bgcolor']
LAYOUT_NAMES = ['GSContext', 'GSVertex', 'GSPrimReg', 'GSTexaReg', 'GSTexClutReg', 'GSBitBltBuf', 'GSTrxPos',
                'GSTrxReg', 'GSFrameReg', 'GSTransferCommand', 'GSTransferSnapshot', 'GSRegisters']

GS_PAGE = 8192   # GS local memory page (bytes)
GS_BLOCK = 256   # GS local memory block (bytes)


class CaptureError(Exception):
    pass


# ---- ER-232: the CPU backend state blob (layout "CPU1") ----
# Written by GSCpuBackend::SaveCaptureState (ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp:770-787, C:\rs\recomp\game_build
# as read Thu 26 Nov 2026; patch er142_gs_capture). The same fields GS::er141CompareBackendStates compares
# (gs/gs_frontend.cpp:2562-2624, patch er141_gs_thread). Structs go in as raw bytes (er142Put, gs_cpu_backend.cpp:
# 752-757), so their padding bytes are in the blob and hold whatever the memory held.
# Struct members: include/runtime/gs/gs_types.h. Offsets inside the structs: offsetof / sizeof printed by MSVC x64
# (/std:c++20) from that header, Thu 26 Nov 2026; the sizes are also checked against each capture's layout fingerprint.

BE_TAG = b'CPU1'               # kEr142CpuStateTag 0x31555043 (gs_cpu_backend.cpp:750, written :774)

BE_CLUT_OFF = 4                # m_clut, std::array<uint16_t, 512> (gs_cpu_backend.h:109; written .cpp:775)
BE_CBP_OFF = 1028              # m_clutCbp, std::array<uint32_t, 2> (gs_cpu_backend.h:110; .cpp:776)
BE_PAGE_OFF = 1036             # texture page cache bytes, kPageSize 8192 (gs_texture_page_cache.h:13; .cpp:778-779)
BE_PAGEBASE_OFF = 9228         # TexturePageCache::PageBase(), written as 4 bytes (.cpp:780)
BE_CMD_OFF = 9232              # m_transfer, GSTransferCommand, 36 bytes (gs_cpu_backend.h:113; .cpp:781)
BE_STATE_OFF = 9268            # m_transferState, GSTransferSnapshot, 32 bytes (gs_cpu_backend.h:114; .cpp:782)
BE_L2HSIZE_OFF = 9300          # u64 m_localToHostBuffer.size() (.cpp:783)
BE_L2H_OFF = 9308              # the buffer bytes (.cpp:784); then u64 m_localToHostReadPos (.cpp:785)

# (name, offset inside the struct, size); the comment is the member's line in gs_types.h
BE_CMD_FIELDS = [
    ('bitbltbuf.sbp', 0, 4),    # 210 (GSBitBltBuf, 208-216; at 0 in GSTransferCommand, 261)
    ('bitbltbuf.sbw', 4, 1),    # 211
    ('bitbltbuf.spsm', 5, 1),   # 212; bytes 6-7 padding
    ('bitbltbuf.dbp', 8, 4),    # 213
    ('bitbltbuf.dbw', 12, 1),   # 214
    ('bitbltbuf.dpsm', 13, 1),  # 215; bytes 14-15 padding
    ('trxpos.ssax', 16, 2),     # 220 (GSTrxPos, 218-225; at 16, 262)
    ('trxpos.ssay', 18, 2),     # 221
    ('trxpos.dsax', 20, 2),     # 222
    ('trxpos.dsay', 22, 2),     # 223
    ('trxpos.dir', 24, 1),      # 224; byte 25 padding
    ('trxreg.rrw', 26, 2),      # 229 (GSTrxReg, 227-231; at 26, 263)
    ('trxreg.rrh', 28, 2),      # 230; bytes 30-31 padding
    ('direction', 32, 4),       # 264
]
BE_STATE_FIELDS = [             # GSTransferSnapshot, gs_types.h 267-275
    ('x', 0, 4),                # 269
    ('y', 4, 4),                # 270
    ('totalPixels', 8, 4),      # 271
    ('copiedPixels', 12, 4),    # 272
    ('direction', 16, 4),       # 273; bytes 20-23 padding
    ('localToHostPendingBytes', 24, 8),  # 274 (size_t)
]
BE_CMD_PADDING = [6, 7, 14, 15, 25, 30, 31]
BE_STATE_PADDING = [20, 21, 22, 23]
BE_PADDING = [BE_CMD_OFF + i for i in BE_CMD_PADDING] + [BE_STATE_OFF + i for i in BE_STATE_PADDING]
# sizeof values the offsets above hold for, by name in the capture's layout fingerprint
BE_SIZES = {'GSBitBltBuf': 16, 'GSTrxPos': 10, 'GSTrxReg': 4, 'GSTransferCommand': 36, 'GSTransferSnapshot': 32}


def be_layout_problem(blob, layout):
    """None if the blob can be read with the layout above, else the reason it cannot."""
    for name, size in BE_SIZES.items():
        i = LAYOUT_NAMES.index(name)
        if i >= len(layout) or layout[i] != size:
            return 'sizeof(%s) in the capture is %s, this tool knows %d' % (
                name, layout[i] if i < len(layout) else 'missing', size)
    if blob[:4] != BE_TAG:
        return 'tag is not CPU1'
    if len(blob) < BE_L2H_OFF + 8:
        return 'blob too short (%d bytes)' % len(blob)
    n = struct.unpack_from('<Q', blob, BE_L2HSIZE_OFF)[0]
    if len(blob) != BE_L2H_OFF + n + 8:
        return 'blob is %d bytes, its local-to-host size %d implies %d' % (len(blob), n, BE_L2H_OFF + n + 8)
    return None


def be_fields(blob):
    """(name, offset, size, element size or 0) of every field of a blob that be_layout_problem accepts."""
    n = struct.unpack_from('<Q', blob, BE_L2HSIZE_OFF)[0]
    f = [('layout tag', 0, 4, 0),
         ('CLUT buffer m_clut', BE_CLUT_OFF, 1024, 2),
         ('CBP0 / CBP1 m_clutCbp', BE_CBP_OFF, 8, 4),
         ('texture page cache bytes', BE_PAGE_OFF, 8192, 1),
         ('texture page cache page base', BE_PAGEBASE_OFF, 4, 0)]
    f += [('transfer command ' + name, BE_CMD_OFF + o, s, 0) for name, o, s in BE_CMD_FIELDS]
    f += [('transfer state ' + name, BE_STATE_OFF + o, s, 0) for name, o, s in BE_STATE_FIELDS]
    f += [('local-to-host buffer size', BE_L2HSIZE_OFF, 8, 0),
          ('local-to-host buffer', BE_L2H_OFF, n, 1),
          ('local-to-host read position', BE_L2H_OFF + n, 8, 0)]
    return f


def be_compare(a, b):
    """Field-by-field compare of two blobs be_layout_problem accepts: (lines naming differing fields, offsets of
    differing padding bytes)."""
    lines = []
    # fields are matched by name: the read position moves when the local-to-host sizes differ
    fb = {f[0]: f for f in be_fields(b)}
    for name, off, size, elem in be_fields(a):
        _, off_b, size_b, _ = fb[name]
        xa, xb = a[off:off + size], b[off_b:off_b + size_b]
        if xa == xb:
            continue
        if elem == 0:
            lines.append('backend state, %s (blob byte %d): A 0x%0*X / B 0x%0*X' %
                         (name, off, size * 2, int.from_bytes(xa, 'little'),
                          size_b * 2, int.from_bytes(xb, 'little')))
            continue
        d = first_diff(xa, xb)
        i = d // elem
        count = sum(1 for k in range(0, min(len(xa), len(xb)), elem) if xa[k:k + elem] != xb[k:k + elem])
        extra = ', lengths %d / %d' % (len(xa), len(xb)) if len(xa) != len(xb) else ''
        lines.append('backend state, %s: %d element(s) differ%s; first [%d] (blob byte %d): A %s / B %s' %
                     (name, count, extra, i, off + i * elem, xa[i * elem:i * elem + 8].hex() or '(none)',
                      xb[i * elem:i * elem + 8].hex() or '(none)'))
    pad = [o for o in BE_PADDING if a[o] != b[o]]
    return lines, pad


def padding_text(pad):
    where = ['%d (transfer %s +%d)' % ((o, 'command', o - BE_CMD_OFF) if o < BE_STATE_OFF else
                                       (o, 'state', o - BE_STATE_OFF)) for o in pad]
    return ('backend state: %d struct padding byte(s) differ, not counted as a difference: blob byte %s' %
            (len(pad), ', '.join(where)))


def reg_name(r):
    return GS_REGS.get(r, 'reg 0x%02X' % r)


def packed_desc_name(d):
    # GS::writeRegisterPacked: 0x0E = A+D (register address in the high qword), 0x0F = NOP, others = that register
    if d == 0x0E:
        return 'A+D'
    if d == 0x0F:
        return 'NOP'
    return reg_name(d)


class Reader:
    def __init__(self, data, path):
        self.d, self.p, self.path = data, 0, path

    def take(self, n, what):
        if self.p + n > len(self.d):
            raise CaptureError('%s: truncated while reading %s (offset %d)' % (self.path, what, self.p))
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def u32(self, what):
        return struct.unpack('<I', self.take(4, what))[0]

    def u64(self, what):
        return struct.unpack('<Q', self.take(8, what))[0]

    def blob32(self, what):
        n = self.u32(what + ' length')
        off = self.p
        return off, self.take(n, what)


class Record:
    __slots__ = ('index', 'kind', 'offset', 'payload')

    def __init__(self, index, kind, offset, payload):
        self.index, self.kind, self.offset, self.payload = index, kind, offset, payload

    @property
    def name(self):
        return KINDS.get(self.kind, 'kind %d' % self.kind)


class Capture:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            data = f.read()
        r = Reader(data, path)
        if r.take(8, 'magic') != MAGIC:
            raise CaptureError('%s: not an ER-142 capture (magic)' % path)
        self.version = r.u32('version')
        if self.version != VERSION:
            raise CaptureError('%s: format version %d, this tool reads %d' % (path, self.version, VERSION))
        n = r.u32('layout count')
        self.layout = [r.u32('layout') for _ in range(n)]
        mlen = r.u32('meta length')
        self.meta = r.take(mlen, 'meta').decode('utf-8', 'replace')
        self.start_tick = r.u64('start tick')
        self.frames_asked = r.u32('frames asked')
        self.frames_recorded = r.u32('frames recorded')
        self.start_mxcsr = r.u32('start MXCSR')
        self.priv = [r.u64('priv') for _ in range(20)]
        self.fe_off, self.fe = r.blob32('frontend state')
        self.be_off, self.be = r.blob32('backend state')
        self.vram0_off, self.vram0 = r.blob32('start local memory')
        ops_len = r.u64('op stream length')
        self.op_count = r.u64('op record count')
        self.ops_off = r.p
        ops = r.take(ops_len, 'op stream')
        self.vram1_off, self.vram1 = r.blob32('end local memory')
        self.end_sha = r.take(32, 'end SHA-256')
        self.trailing = len(data) - r.p
        self.records = []
        p, i = 0, 0
        while p < len(ops):
            if p + 5 > len(ops):
                raise CaptureError('%s: op %d header truncated' % (path, i))
            kind = ops[p]
            ln = struct.unpack_from('<I', ops, p + 1)[0]
            if p + 5 + ln > len(ops):
                raise CaptureError('%s: op %d payload truncated' % (path, i))
            self.records.append(Record(i, kind, self.ops_off + p, ops[p + 5:p + 5 + ln]))
            p += 5 + ln
            i += 1
        if len(self.records) != self.op_count:
            raise CaptureError('%s: header says %d op records, the stream holds %d' %
                               (path, self.op_count, len(self.records)))

    def meta_dict(self):
        out = {}
        for line in self.meta.splitlines():
            if '=' in line:
                k, v = line.split('=', 1)
                out[k] = v
        return out


# ---- record decoding ----

def gif_items(data):
    """Walk a GIF packet the way GS::processGIFPacket does. Yields (start, end, text, value_fmt) for each
    16-byte tag, each PACKED qword, each REGLIST word and each IMAGE run. value_fmt(bytes) -> str."""
    items = []
    off, tag_no, n = 0, 0, len(data)
    while off + 16 <= n:
        lo, hi = struct.unpack_from('<QQ', data, off)
        nloop = lo & 0x7FFF
        eop = (lo >> 15) & 1
        pre = (lo >> 46) & 1
        prim = (lo >> 47) & 0x7FF
        flg = (lo >> 58) & 3
        nreg = (lo >> 60) & 0xF or 16
        regs = [(hi >> (4 * i)) & 0xF for i in range(nreg)]
        fmt = ('PACKED', 'REGLIST', 'IMAGE', 'IMAGE(FLG=3)')[flg]
        items.append((off, off + 16, 'GIF tag %d: NLOOP=%d EOP=%d PRE=%d PRIM=0x%03X FLG=%s NREG=%d REGS=[%s]' %
                      (tag_no, nloop, eop, pre, prim, fmt, nreg, ','.join(packed_desc_name(x) for x in regs)
                       if flg == 0 else ','.join(reg_name(x) for x in regs) if flg == 1 else '-'), None))
        off += 16
        if flg == 0:
            for loop in range(nloop):
                for ri, d in enumerate(regs):
                    if off + 16 > n:
                        return items
                    q_lo, q_hi = struct.unpack_from('<QQ', data, off)
                    if d == 0x0E:
                        what = 'A+D %s' % reg_name(q_hi & 0xFF)
                    else:
                        what = packed_desc_name(d)
                    items.append((off, off + 16, 'tag %d loop %d reg %d (%s)' % (tag_no, loop, ri, what),
                                  'packed'))
                    off += 16
        elif flg == 1:
            for loop in range(nloop):
                for ri, d in enumerate(regs):
                    if off + 8 > n:
                        return items
                    items.append((off, off + 8, 'tag %d loop %d reg %d (%s)' % (tag_no, loop, ri, reg_name(d)),
                                  'word'))
                    off += 8
            if (nloop * nreg) & 1:
                off += 8
        else:
            img = min(nloop * 16, n - off)
            items.append((off, off + img, 'tag %d IMAGE data (%d bytes)' % (tag_no, img), 'image'))
            off += img
        tag_no += 1
    if off < n:
        items.append((off, n, 'trailing %d bytes after the last tag' % (n - off), 'image'))
    return items


def fmt_value(kind, b):
    if kind == 'packed' and len(b) == 16:
        lo, hi = struct.unpack('<QQ', b)
        return 'lo=0x%016X hi=0x%016X' % (lo, hi)
    if kind == 'word' and len(b) == 8:
        return '0x%016X' % struct.unpack('<Q', b)[0]
    return b.hex()


def first_diff(a, b):
    n = min(len(a), len(b))
    step = 4096
    for s in range(0, n, step):
        if a[s:s + step] != b[s:s + step]:
            for i in range(s, min(s + step, n)):
                if a[i] != b[i]:
                    return i
    return n if len(a) != len(b) else -1


def payload_fields(kind, p):
    """(name, offset, size, format) list of a record payload's fixed fields; data blobs as ('data', off, len)."""
    f = []
    if kind == 1:
        f = [('size', 0, 4), ('data', 4, len(p) - 4)]
    elif kind == 2:
        f = [('live result', 0, 1), ('size', 1, 4), ('data', 5, len(p) - 5)]
    elif kind == 3:
        f = [('BITBLTBUF', 0, 8), ('TRXPOS', 8, 8), ('TRXREG', 16, 8), ('TRXDIR', 24, 8), ('size', 32, 4),
             ('data', 36, len(p) - 36)]
    elif kind == 4:
        f = [('register', 0, 1), ('value', 1, 8)]
    elif kind == 7:
        f = [('VBlank tick', 0, 8), ('has frame', 8, 1), ('width', 9, 4), ('height', 13, 4), ('display FBP', 17, 4),
             ('source FBP', 21, 4), ('used preferred', 25, 1), ('pixel bytes', 26, 4), ('pixel SHA-256', 30, 32)]
    elif kind == 8:
        f = [('context', 0, 4), ('RGBA', 4, 4), ('live result', 8, 1)]
    elif kind == 9:
        f = [('RGBA', 0, 4), ('live result', 4, 1)]
    elif kind == 10:
        f = [('max bytes', 0, 4), ('live count', 4, 4), ('bytes SHA-256', 8, 32)]
    elif kind == 11:
        f = [(n, 4 * i, 4) for i, n in enumerate(['psm', 'base', 'bw', 'x', 'y', 'value'])]
    elif kind == 12:
        f = [(n, 8 * i, 8) for i, n in enumerate(PRIV_REC_NAMES)]
    elif kind == 13:
        f = [('MXCSR', 0, 4)]
    return f


def field_text(p, off, size):
    b = p[off:off + size]
    if size in (1, 4, 8) and len(b) == size:
        v = int.from_bytes(b, 'little')
        return '0x%0*X' % (size * 2, v)
    return b.hex() if size <= 32 else '%d bytes' % len(b)


def describe_record(rec):
    p, k = rec.payload, rec.kind
    if k == 1:
        n = struct.unpack_from('<I', p, 0)[0] if len(p) >= 4 else 0
        items = gif_items(p[4:])
        tags = sum(1 for it in items if it[3] is None)
        return 'GIF packet, %d bytes, %d tag(s)' % (n, tags)
    if k == 4 and len(p) >= 9:
        return 'writeRegister %s = 0x%016X' % (reg_name(p[0]), struct.unpack_from('<Q', p, 1)[0])
    if k == 13 and len(p) >= 4:
        return 'MXCSR 0x%08X' % struct.unpack_from('<I', p, 0)[0]
    parts = []
    for name, off, size in payload_fields(k, p):
        if name == 'data':
            parts.append('%d data bytes' % size)
        else:
            parts.append('%s=%s' % (name, field_text(p, off, size)))
    return ', '.join(parts) if parts else '(no payload)'


def explain_record_diff(ra, rb):
    """Lines naming where two records of the same kind differ."""
    pa, pb = ra.payload, rb.payload
    k = ra.kind
    pos = first_diff(pa, pb)
    lines = []
    if k == 1:
        data_a, data_b = pa[4:], pb[4:]
        if len(pa) != len(pb):
            lines.append('packet size A %d bytes, B %d bytes' % (len(data_a), len(data_b)))
        dpos = first_diff(data_a, data_b)
        if dpos < 0:
            return lines or ['(size field only)']
        items = gif_items(data_a)
        hit = next((it for it in items if it[0] <= dpos < it[1]), None)
        lines.append('first differing byte: packet offset %d (qword %d)' % (dpos, dpos // 16))
        if hit is None:
            lines.append('past the end of A\'s packet')
            return lines
        s, e, text, vk = hit
        items_b = gif_items(data_b)
        hb = next((it for it in items_b if it[0] == s), None)
        lines.append('in: ' + text)
        if vk is not None and hb is not None and hb[2] != text:
            lines.append('    B decodes it as: ' + hb[2])
        if vk is None:
            # the tag itself: show both decodings
            lines.append('A: ' + text)
            lines.append('B: ' + (hb[2] if hb else '(no tag at this offset)'))
            lines.append('raw tag A: ' + fmt_value('packed', data_a[s:e]))
            lines.append('raw tag B: ' + fmt_value('packed', data_b[s:e]))
            if hb and hb[2] == text:
                lines.append('(the decoded fields agree: the change is in tag bits GS::processGIFPacket does not '
                             'read: bits 16-45, or REGS nibbles past NREG)')
        elif vk == 'image':
            lines.append('A bytes %s' % data_a[dpos:dpos + 16].hex())
            lines.append('B bytes %s' % data_b[dpos:dpos + 16].hex())
        else:
            lines.append('A: ' + fmt_value(vk, data_a[s:e]))
            lines.append('B: ' + fmt_value(vk, data_b[s:e]))
        return lines
    fields = payload_fields(k, pa)
    if len(pa) != len(pb):
        lines.append('payload length A %d, B %d' % (len(pa), len(pb)))
    for name, off, size in fields:
        if pa[off:off + size] != pb[off:off + size]:
            if name == 'data':
                d = first_diff(pa[off:off + size], pb[off:off + size])
                lines.append('data differs from data byte %d: A %s / B %s' %
                             (d, pa[off + d:off + d + 16].hex(), pb[off + d:off + d + 16].hex()))
            elif k == 4 and name == 'register':
                lines.append('register: A %s / B %s' % (reg_name(pa[0]), reg_name(pb[0])))
            elif k == 12:
                lines.append('%s: A %s / B %s' % (name, field_text(pa, off, size), field_text(pb, off, size)))
            else:
                extra = ' (%s)' % reg_name(pa[0]) if k == 4 else ''
                lines.append('%s%s: A %s / B %s' % (name, extra, field_text(pa, off, size),
                                                    field_text(pb, off, size)))
    if not lines and pos >= 0:
        lines.append('first differing payload byte %d' % pos)
    return lines


def vram_regions(a, b, gap=64):
    """Runs of differing bytes (runs closer than `gap` merged): list of (start, end, differing byte count)."""
    regions = []
    n = min(len(a), len(b))
    step = 4096
    cur = None
    for s in range(0, n, step):
        ca, cb = a[s:s + step], b[s:s + step]
        if ca == cb:
            continue
        for i in range(len(ca)):
            if ca[i] != cb[i]:
                addr = s + i
                if cur and addr - cur[1] < gap:
                    cur[1] = addr + 1
                    cur[2] += 1
                else:
                    if cur:
                        regions.append(tuple(cur))
                    cur = [addr, addr + 1, 1]
    if cur:
        regions.append(tuple(cur))
    if len(a) != len(b):
        regions.append((n, max(len(a), len(b)), abs(len(a) - len(b))))
    return regions


def region_text(a, b, reg):
    s, e, cnt = reg
    pages = '%d' % (s // GS_PAGE) if s // GS_PAGE == (e - 1) // GS_PAGE else '%d-%d' % (s // GS_PAGE,
                                                                                         (e - 1) // GS_PAGE)
    show = min(16, e - s)
    return ('0x%06X-0x%06X (%d bytes, %d differ; GS page %s, block %d, word address 0x%05X)\n'
            '        A %s\n        B %s' % (s, e, e - s, cnt, pages, s // GS_BLOCK, s // 4,
                                            a[s:s + show].hex(' '), b[s:s + show].hex(' ')))


# ---- comparison ----

def filtered(cap, ignore):
    drop = set()
    if 'mxcsr' in ignore:
        drop.add(13)
    if 'priv' in ignore:
        drop.add(12)
    return [r for r in cap.records if r.kind not in drop]


def records_equal(ra, rb, ignore):
    if ra.kind != rb.kind:
        return False
    if ra.kind == 7 and 'ticks' in ignore:
        return ra.payload[8:] == rb.payload[8:]
    return ra.payload == rb.payload


def raw_blob_line(name, xa, xb):
    d = first_diff(xa, xb)
    if d < 0:
        return None
    return ('%s: first differing byte %d of %d / %d (A %s / B %s)' %
            (name, d, len(xa), len(xb), xa[d:d + 8].hex(), xb[d:d + 8].hex()))


def compare_start(a, b, ignore, raw_state=False):
    """(lines naming start-state differences, differing backend-state padding offsets, which are not differences)."""
    out = []
    pad = []
    if a.layout != b.layout:
        for i, (x, y) in enumerate(zip(a.layout, b.layout)):
            if x != y:
                out.append('layout fingerprint: sizeof(%s) A %d / B %d' %
                           (LAYOUT_NAMES[i] if i < len(LAYOUT_NAMES) else '#%d' % i, x, y))
        if len(a.layout) != len(b.layout):
            out.append('layout fingerprint: %d entries / %d' % (len(a.layout), len(b.layout)))
    if 'ticks' not in ignore and a.start_tick != b.start_tick:
        out.append('start VBlank tick: A %d / B %d' % (a.start_tick, b.start_tick))
    if a.frames_recorded != b.frames_recorded:
        out.append('frames recorded: A %d / B %d' % (a.frames_recorded, b.frames_recorded))
    if 'mxcsr' not in ignore and a.start_mxcsr != b.start_mxcsr:
        out.append('start MXCSR: A 0x%08X / B 0x%08X' % (a.start_mxcsr, b.start_mxcsr))
    for i, (x, y) in enumerate(zip(a.priv, b.priv)):
        if x != y and not (i == PRIV_TICK and 'ticks' in ignore):
            out.append('start privileged register %s: A 0x%016X / B 0x%016X' % (PRIV_NAMES[i], x, y))
    if 'start' not in ignore:
        line = raw_blob_line('frontend state (FE01)', a.fe, b.fe)
        if line:
            out.append(line)
        if a.be != b.be:
            problem = None
            if not raw_state:
                problem = be_layout_problem(a.be, a.layout) or be_layout_problem(b.be, b.layout)
            if raw_state or problem:
                if problem:
                    out.append('backend state: not compared field by field (%s); byte compare:' % problem)
                out.append(raw_blob_line('backend state (CPU1)', a.be, b.be))
            else:
                lines, pad = be_compare(a.be, b.be)
                out += lines
    return out, pad


class Result:
    def __init__(self):
        self.start = []
        self.padding = []      # differing backend-state padding offsets (not a difference)
        self.first_op = None   # (index A, index B, lines)
        self.op_diffs = 0
        self.len_a = self.len_b = 0
        self.vram_start = []
        self.vram_end = []
        self.sha_ok = (True, True)

    @property
    def differs(self):
        return bool(self.start or self.first_op or self.vram_start or self.vram_end)


def compare(a, b, ignore, raw_state=False):
    res = Result()
    res.start, res.padding = compare_start(a, b, ignore, raw_state)
    if 'start' not in ignore:
        res.vram_start = vram_regions(a.vram0, b.vram0)
    if 'vram' not in ignore:
        res.vram_end = vram_regions(a.vram1, b.vram1)
    res.sha_ok = (hashlib.sha256(a.vram1).digest() == a.end_sha, hashlib.sha256(b.vram1).digest() == b.end_sha)
    fa, fb = filtered(a, ignore), filtered(b, ignore)
    res.len_a, res.len_b = len(fa), len(fb)
    res.fa, res.fb = fa, fb
    res.diff_pairs = []
    for i in range(min(len(fa), len(fb))):
        if not records_equal(fa[i], fb[i], ignore):
            res.op_diffs += 1
            res.diff_pairs.append(i)
    if res.diff_pairs or len(fa) != len(fb):
        i = res.diff_pairs[0] if res.diff_pairs else min(len(fa), len(fb))
        res.first_op = i
    return res


def op_label(rec):
    return 'op %d (%s, file offset 0x%X)' % (rec.index, rec.name, rec.offset)


def frame_of(cap_records):
    """Frame number of each record: a Priv record whose DISPFB1 differs from the previous Priv record's starts a
    new frame. (A one-frame capture has no such record inside its stream: the swap ends the capture.)"""
    frames, f, last = [], 0, None
    for r in cap_records:
        if r.kind == 12 and len(r.payload) >= 24:
            d1 = struct.unpack_from('<Q', r.payload, 16)[0]
            if last is not None and d1 != last:
                f += 1
            last = d1
        frames.append(f)
    return frames


def print_diff(a, b, res, maxn, ignore):
    print('A: %s' % a.path)
    print('B: %s' % b.path)
    if ignore:
        print('ignoring: %s' % ', '.join(sorted(ignore)))
    for path, ok in ((a.path, res.sha_ok[0]), (b.path, res.sha_ok[1])):
        if not ok:
            print('WARNING: %s: stored end-VRAM SHA-256 does not match its end local memory' % path)
    if a.layout != b.layout:
        print('WARNING: the layout fingerprints differ: the state blobs are not comparable byte for byte')
    print()
    print('Start state: %s' % ('equal' if not res.start and not res.vram_start else 'DIFFERS'))
    for line in res.start:
        print('  ' + line)
    if res.padding:
        print('  note: ' + padding_text(res.padding))
    if res.vram_start:
        nbytes = sum(r[2] for r in res.vram_start)
        print('  start local memory: %d region(s), %d bytes differ; first:' % (len(res.vram_start), nbytes))
        for reg in res.vram_start[:maxn]:
            print('    ' + region_text(a.vram0, b.vram0, reg))
    print()
    print('Op stream: A %d records, B %d records (after --ignore); %d paired records differ' %
          (res.len_a, res.len_b, res.op_diffs))
    if res.first_op is None:
        print('  equal')
    else:
        i = res.first_op
        fa, fb = res.fa, res.fb
        frames_a = frame_of(fa)
        if i < len(fa) and i < len(fb):
            ra, rb = fa[i], fb[i]
            print('  FIRST DIFFERENCE at paired record %d (frame %d): A %s, B %s' %
                  (i, frames_a[i], op_label(ra), op_label(rb)))
            if ra.kind != rb.kind:
                print('    kinds differ')
                print('    A: ' + describe_record(ra))
                print('    B: ' + describe_record(rb))
            else:
                print('    A: ' + describe_record(ra))
                print('    B: ' + describe_record(rb))
                for line in explain_record_diff(ra, rb):
                    print('    ' + line)
        else:
            longer, rest = ('A', fa[i:]) if len(fa) > len(fb) else ('B', fb[i:])
            print('  the streams agree up to record %d; %s has %d more: first %s' %
                  (i, longer, len(rest), op_label(rest[0])))
        if len(res.diff_pairs) > 1:
            print('  further differing paired records (index: A op / B op, kinds):')
            for j in res.diff_pairs[1:maxn]:
                print('    %d: A op %d %s / B op %d %s' % (j, fa[j].index, fa[j].name, fb[j].index, fb[j].name))
            if len(res.diff_pairs) > maxn:
                print('    ... %d more' % (len(res.diff_pairs) - maxn))
        if res.len_a != res.len_b:
            print('  NOTE: the record counts differ, so pairing by index after the first difference may be '
                  'misaligned; only the first difference is certain')
    print()
    if 'vram' in ignore:
        print('End local memory: not compared (--ignore vram)')
    elif not res.vram_end:
        print('End local memory: equal (SHA-256 %s)' % a.end_sha.hex())
    else:
        nbytes = sum(r[2] for r in res.vram_end)
        print('End local memory: DIFFERS, %d region(s), %d bytes (SHA-256 A %s..., B %s...); first:' %
              (len(res.vram_end), nbytes, hashlib.sha256(a.vram1).hexdigest()[:16],
               hashlib.sha256(b.vram1).hexdigest()[:16]))
        for reg in res.vram_end[:maxn]:
            print('    ' + region_text(a.vram1, b.vram1, reg))
        if len(res.vram_end) > maxn:
            print('    ... %d more region(s)' % (len(res.vram_end) - maxn))
    print()
    print('RESULT: %s' % ('DIFFERENT' if res.differs else 'IDENTICAL (0 differences)'))


# ---- commands ----

def parse_ignore(text):
    allowed = {'mxcsr', 'priv', 'ticks', 'start', 'vram'}
    got = {x.strip().lower() for x in (text or '').split(',') if x.strip()}
    bad = got - allowed
    if bad:
        raise CaptureError('--ignore: unknown %s (allowed: %s)' % (', '.join(sorted(bad)), ', '.join(sorted(allowed))))
    return got


def cmd_info(args):
    c = Capture(args.file)
    print('file: %s' % c.path)
    print('format v%d; layout %s' % (c.version, ', '.join('%s=%d' % (n, v) for n, v in zip(LAYOUT_NAMES, c.layout))))
    for line in c.meta.splitlines():
        print('meta: ' + line)
    print('start VBlank tick %d; frames asked %d, recorded %d; start MXCSR 0x%08X' %
          (c.start_tick, c.frames_asked, c.frames_recorded, c.start_mxcsr))
    print('privileged: ' + ', '.join('%s=0x%X' % (n, v) for n, v in zip(PRIV_NAMES, c.priv)))
    print('frontend state %d bytes, backend state %d bytes, start / end local memory %d / %d bytes' %
          (len(c.fe), len(c.be), len(c.vram0), len(c.vram1)))
    counts = {}
    for r in c.records:
        counts[r.name] = counts.get(r.name, 0) + 1
    print('op records %d: %s' % (len(c.records), ', '.join('%s %d' % kv for kv in sorted(counts.items()))))
    # self-checks: every GIF packet walks to its end; stored SHA-256 matches
    gif_bad = 0
    tags = 0
    for r in c.records:
        if r.kind == 1:
            items = gif_items(r.payload[4:])
            tags += sum(1 for it in items if it[3] is None)
            if items and items[-1][2].startswith('trailing'):
                gif_bad += 1
    frames = frame_of(c.records)
    print('GIF tags %d; packets with bytes left after the last tag: %d; frames in stream (DISPFB1 changes + 1): %d'
          % (tags, gif_bad, (frames[-1] + 1) if frames else 0))
    ok = hashlib.sha256(c.vram1).digest() == c.end_sha
    print('end local memory SHA-256 %s (%s the stored digest)' % (c.end_sha.hex(), 'matches' if ok else 'DOES NOT match'))
    if c.trailing:
        print('WARNING: %d bytes after the end SHA-256' % c.trailing)
    if args.ops:
        for r in c.records[:args.ops]:
            print('  %5d %-18s @0x%07X %s' % (r.index, r.name, r.offset, describe_record(r)))
    return 0 if ok and not c.trailing else 1


def cmd_diff(args):
    ignore = parse_ignore(args.ignore)
    a, b = Capture(args.a), Capture(args.b)
    res = compare(a, b, ignore, args.raw_state)
    print_diff(a, b, res, args.max, ignore)
    return 1 if res.differs else 0


def summary_line(name, a, b, res):
    note = '  (%d backend-state padding byte(s) differ, not counted)' % len(res.padding) if res.padding else ''
    if not res.differs:
        return '%-40s IDENTICAL  ops %d%s' % (name, res.len_a, note)
    parts = []
    if res.start or res.vram_start:
        parts.append('start state (%d item(s), %d VRAM bytes)' %
                     (len(res.start), sum(r[2] for r in res.vram_start)))
    if res.first_op is not None:
        i = res.first_op
        if i < len(res.fa) and i < len(res.fb):
            parts.append('first op diff #%d (A op %d %s / B op %d %s), %d paired differ' %
                         (i, res.fa[i].index, res.fa[i].name, res.fb[i].index, res.fb[i].name, res.op_diffs))
        else:
            parts.append('streams agree to #%d, counts %d / %d' % (i, res.len_a, res.len_b))
    if res.vram_end:
        r0 = res.vram_end[0]
        parts.append('end VRAM %d bytes in %d region(s), first 0x%06X' %
                     (sum(r[2] for r in res.vram_end), len(res.vram_end), r0[0]))
    return '%-40s DIFFERENT  %s%s' % (name, '; '.join(parts), note)


def cmd_summary(args):
    ignore = parse_ignore(args.ignore)
    pairs = []
    if args.dirs:
        da, db = args.dirs
        common = sorted(set(os.listdir(da)) & set(os.listdir(db)))
        pairs = [(os.path.join(da, n), os.path.join(db, n)) for n in common if n.endswith('.er142gs')]
    if args.files:
        if len(args.files) % 2:
            raise CaptureError('summary: files must come in pairs A B')
        pairs += list(zip(args.files[0::2], args.files[1::2]))
    if not pairs:
        raise CaptureError('summary: no pairs')
    any_diff = False
    for pa, pb in pairs:
        a, b = Capture(pa), Capture(pb)
        res = compare(a, b, ignore, args.raw_state)
        any_diff |= res.differs
        name = os.path.basename(pa) if os.path.basename(pa) == os.path.basename(pb) else \
            '%s ~ %s' % (os.path.basename(pa), os.path.basename(pb))
        print(summary_line(name, a, b, res))
        if args.frames:
            fra, frb = frame_of(res.fa), frame_of(res.fb)
            na = (fra[-1] + 1) if fra else 0
            nb = (frb[-1] + 1) if frb else 0
            for f in range(max(na, nb)):
                ia = [k for k, x in enumerate(fra) if x == f]
                ib = [k for k, x in enumerate(frb) if x == f]
                ra = [res.fa[k] for k in ia]
                rb = [res.fb[k] for k in ib]
                diff = sum(1 for x, y in zip(ra, rb) if not records_equal(x, y, ignore))
                first = next((j for j, (x, y) in enumerate(zip(ra, rb)) if not records_equal(x, y, ignore)), None)
                state = 'equal' if diff == 0 and len(ra) == len(rb) else \
                    'differ: %d paired, first at frame record %d (A op %d)' % (
                        diff, first, ra[first].index) if first is not None else 'counts differ'
                print('    frame %3d: ops A %5d / B %5d  %s' % (f, len(ra), len(rb), state))
    return 1 if any_diff else 0


def cmd_mutate(args):
    src = Capture(args.src)
    if os.path.abspath(args.src) == os.path.abspath(args.dst):
        raise CaptureError('mutate: DST must differ from SRC')
    shutil.copyfile(args.src, args.dst)
    if args.vram:
        base = src.vram1_off if args.vram == 'end' else src.vram0_off
        if not 0 <= args.addr < len(src.vram1):
            raise CaptureError('mutate: --addr out of range')
        pos = base + args.addr
        what = '%s local memory byte 0x%06X' % (args.vram, args.addr)
    else:
        if args.op is None or args.byte is None:
            raise CaptureError('mutate: give --op N --byte K, or --vram end|start --addr X')
        if not 0 <= args.op < len(src.records):
            raise CaptureError('mutate: --op out of range (0..%d)' % (len(src.records) - 1))
        rec = src.records[args.op]
        if not 0 <= args.byte < len(rec.payload):
            raise CaptureError('mutate: --byte out of range (payload %d bytes)' % len(rec.payload))
        pos = rec.offset + 5 + args.byte
        what = 'op %d (%s) payload byte %d' % (args.op, rec.name, args.byte)
    with open(args.dst, 'r+b') as f:
        f.seek(pos)
        old = f.read(1)[0]
        f.seek(pos)
        f.write(bytes([old ^ args.xor]))
    print('%s: %s at file offset 0x%X: 0x%02X -> 0x%02X (stored SHA-256 left as it was)' %
          (args.dst, what, pos, old, old ^ args.xor))
    return 0


def synthetic_backend(l2h=b'\x11\x22\x33\x44'):
    """A made-up CPU1 blob (no game data): every byte nonzero-patterned, l2h as the local-to-host buffer."""
    head = bytearray((i * 7 + 3) & 0xFF for i in range(BE_L2HSIZE_OFF))
    head[:4] = BE_TAG
    return bytes(head) + struct.pack('<Q', len(l2h)) + l2h + struct.pack('<Q', 2)


def synthetic_capture(path, backend, layout=None):
    """A minimal valid format-v1 capture with no op records and 256 bytes of "local memory"."""
    layout = layout or [BE_SIZES.get(n, 1) for n in LAYOUT_NAMES]
    vram = bytes(256)
    blob = lambda x: struct.pack('<I', len(x)) + x
    out = MAGIC + struct.pack('<II', VERSION, len(layout)) + struct.pack('<%dI' % len(layout), *layout)
    out += blob(b'') + struct.pack('<QIII', 0, 1, 1, 0) + struct.pack('<20Q', *([0] * 20))
    out += blob(b'FE01') + blob(backend) + blob(vram) + struct.pack('<QQ', 0, 0) + blob(vram)
    out += hashlib.sha256(vram).digest()
    with open(path, 'wb') as f:
        f.write(out)


def flip(blob, *offsets):
    b = bytearray(blob)
    for o in offsets:
        b[o] ^= 0x5A
    return bytes(b)


def cmd_selftest(args):
    failures = []
    count = [0]

    def check(ok, what):
        count[0] += 1
        if not ok:
            failures.append(what)

    base = synthetic_backend()
    # every byte of the blob is either a named field or listed padding, never both
    covered = [0] * len(base)
    for _, off, size, _ in be_fields(base):
        for i in range(off, off + size):
            covered[i] += 1
    for o in BE_PADDING:
        covered[o] += 1
    check(all(c == 1 for c in covered), 'fields + padding do not cover each blob byte exactly once')
    # padding only: no difference, all bytes counted
    lines, pad = be_compare(base, flip(base, *BE_PADDING))
    check(lines == [] and pad == BE_PADDING, 'padding-only blobs reported: %s / %s' % (lines, pad))
    # every field: reported alone, by its name, for a change in its first and in its last byte
    for name, off, size, _ in be_fields(base):
        if name in ('layout tag', 'local-to-host buffer size'):
            continue  # changing these makes the blob unreadable / another length: tested below
        for o in (off, off + size - 1):
            lines, pad = be_compare(base, flip(base, o))
            check(len(lines) == 1 and ('backend state, %s' % name) in lines[0] and not pad,
                  'change at byte %d (%s) reported as %s' % (o, name, lines))
    lines, _ = be_compare(base, synthetic_backend(b'\x11\x22\x33\x44\x55'))
    check([x.split(':')[0].split(' (')[0] for x in lines] ==
          ['backend state, local-to-host buffer size', 'backend state, local-to-host buffer'],
          'a longer local-to-host buffer reported as %s' % lines)
    # whole captures, as diff / summary see them
    with tempfile.TemporaryDirectory() as d:
        def run(be, raw=False, layout=None):
            pa, pb = os.path.join(d, 'a.er142gs'), os.path.join(d, 'b.er142gs')
            synthetic_capture(pa, base, layout)
            synthetic_capture(pb, be, layout)
            return compare(Capture(pa), Capture(pb), set(), raw)
        r = run(flip(base, *BE_PADDING))
        check(not r.differs and len(r.padding) == len(BE_PADDING), 'padding-only captures differ: %s' % r.start)
        r = run(flip(base, *BE_PADDING), raw=True)
        check(r.differs and 'first differing byte %d ' % BE_PADDING[0] in r.start[0],
              '--raw-state did not report the padding byte: %s' % r.start)
        r = run(flip(base, BE_CMD_OFF + 8, BE_CMD_OFF + 6))
        check(r.differs and len(r.start) == 1 and 'transfer command bitbltbuf.dbp' in r.start[0] and
              r.padding == [BE_CMD_OFF + 6], 'dbp + padding change: %s / %s' % (r.start, r.padding))
        r = run(flip(base, 0))
        check(r.differs and 'not compared field by field' in r.start[0], 'bad tag: %s' % r.start)
        r = run(flip(base, BE_CMD_OFF + 6), layout=[1] * len(LAYOUT_NAMES))
        check(r.differs and 'not compared field by field' in r.start[0], 'unknown struct sizes: %s' % r.start)
    for f in failures:
        print('FAIL: ' + f)
    print('selftest: %d checks, %d failed' % (count[0], len(failures)))
    return 1 if failures else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description='ER-177: compare ER-142 GS captures (format v1).')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('info')
    p.add_argument('file')
    p.add_argument('--ops', type=int, default=0, help='also list the first N op records')
    p.set_defaults(fn=cmd_info)
    p = sub.add_parser('diff')
    p.add_argument('a')
    p.add_argument('b')
    p.add_argument('--ignore', default='')
    p.add_argument('--max', type=int, default=8)
    p.add_argument('--raw-state', action='store_true', help='byte compare of the backend state (v1)')
    p.set_defaults(fn=cmd_diff)
    p = sub.add_parser('summary')
    p.add_argument('files', nargs='*')
    p.add_argument('--dirs', nargs=2, metavar=('DIR_A', 'DIR_B'))
    p.add_argument('--ignore', default='')
    p.add_argument('--frames', action='store_true')
    p.add_argument('--raw-state', action='store_true', help='byte compare of the backend state (v1)')
    p.set_defaults(fn=cmd_summary)
    p = sub.add_parser('mutate')
    p.add_argument('src')
    p.add_argument('dst')
    p.add_argument('--op', type=int)
    p.add_argument('--byte', type=int)
    p.add_argument('--vram', choices=['end', 'start'])
    p.add_argument('--addr', type=lambda s: int(s, 0))
    p.add_argument('--xor', type=lambda s: int(s, 0), default=1)
    p.set_defaults(fn=cmd_mutate)
    p = sub.add_parser('selftest')
    p.set_defaults(fn=cmd_selftest)
    args = ap.parse_args(argv)
    try:
        return args.fn(args)
    except BrokenPipeError:
        try:
            sys.stdout = open(os.devnull, 'w')
        except OSError:
            pass
        return 0
    except (CaptureError, OSError) as e:
        print('error: %s' % e, file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
