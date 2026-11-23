#!/usr/bin/env python3
# ER-037: wait for the opcode kernel's DONE word in PCSX2 over PINE (TCP 127.0.0.1:<slot>) and dump the result
# region (docs/recomp_opcodes.md 4.2 A, 4.4 item 2). Read-only: only PINE read commands are sent.
#   pine_dump.py OUT.bin [timeout_seconds=60] [slot=28011]
# PINE messages: u32 size (whole message) + u8 opcode + args; reply u32 size + u8 result (0 = OK) + data.
# Opcodes used: 2 = Read32, 3 = Read64 (address u32).
import socket, struct, sys, time

RES, MAGIC, DONE, MAXRES = 0x00180000, 0x3154504F, 0x454E4F44, 0x40000


def recv_n(s, n):
    b = b''
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c:
            raise IOError('connection closed')
        b += c
    return b


def rd(s, op, addr):
    s.sendall(struct.pack('<IBI', 9, op, addr))
    n = 9 if op == 2 else 13
    hdr = recv_n(s, n)
    size, res = struct.unpack_from('<IB', hdr)
    if res != 0:
        return None
    return struct.unpack_from('<I' if op == 2 else '<Q', hdr, 5)[0]


def main():
    out = sys.argv[1]
    timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0
    slot = int(sys.argv[3]) if len(sys.argv) > 3 else 28011
    t0 = time.time()
    s = None
    last = None
    state = 'NOCONN'
    while time.time() - t0 < timeout:
        try:
            if s is None:
                s = socket.create_connection(('127.0.0.1', slot), timeout=2)
                print('[pine] connected at %.1f s' % (time.time() - t0), flush=True)
            magic, st, prog = rd(s, 2, RES), rd(s, 2, RES + 4), rd(s, 2, RES + 8)
            if (magic, prog) != last:
                print('[pine] t=%.2f magic=%s progress=%s' % (time.time() - t0, '%08X' % magic if magic is not None
                      else '-', '%X' % prog if prog is not None else '-'), flush=True)
                last = (magic, prog)
            if magic == MAGIC and st == DONE:
                state = 'DONE'
                time.sleep(0.2)
                break
            state = 'TIMEOUT'
        except OSError:
            s = None
        time.sleep(0.05)
    if s is None:
        print('[pine] no connection: nothing dumped', flush=True)
        return 2
    size = rd(s, 2, RES + 12)
    if rd(s, 2, RES) != MAGIC or size is None or size < 0x40 or size > MAXRES:
        size = 0x40
    data = bytearray()
    for a in range(RES, RES + size, 8):
        v = rd(s, 3, a)
        data += struct.pack('<Q', v if v is not None else 0xDEADDEADDEADDEAD)
    open(out, 'wb').write(bytes(data))
    print('[pine] %s after %.1f s: dumped 0x%X bytes to %s' % (state, time.time() - t0, size, out), flush=True)
    return 0 if state == 'DONE' else 1


if __name__ == '__main__':
    sys.exit(main())
