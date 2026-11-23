#!/usr/bin/env python3
# ER-037: sanity checks on the linked opcode kernel ELF; writes a rabbitizer (R5900) listing next to it.
#   check_elf.py optest.elf layout.json
import json, os, struct, sys


def read_elf(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'\x7fELF' and d[4] == 1 and d[5] == 1, 'not a 32-bit LE ELF'
    (e_type, e_machine, _, e_entry, e_phoff, e_shoff, _, _, e_phentsize, e_phnum, e_shentsize, e_shnum,
     e_shstrndx) = struct.unpack_from('<HHIIIIIHHHHHH', d, 16)
    phs = [struct.unpack_from('<IIIIIIII', d, e_phoff + i * e_phentsize) for i in range(e_phnum)]
    shs = [struct.unpack_from('<IIIIIIIIII', d, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    syms = {}
    for sh in shs:
        if sh[1] == 2:  # SHT_SYMTAB
            strtab = shs[sh[6]]
            for i in range(sh[5] // 16):
                st_name, st_value, st_size, st_info, _, st_shndx = struct.unpack_from('<IIIBBH', d, sh[4] + 16 * i)
                n = d[strtab[4] + st_name:d.index(b'\0', strtab[4] + st_name)].decode()
                if n:
                    syms[n] = (st_value, st_size, st_info & 15)
    return d, e_type, e_machine, e_entry, phs, syms


def main():
    elf, lay = sys.argv[1], json.load(open(sys.argv[2]))
    d, e_type, e_machine, e_entry, phs, syms = read_elf(elf)
    assert e_type == 2 and e_machine == 8, (e_type, e_machine)
    print('entry 0x%08X' % e_entry)
    text = None
    for p in phs:
        p_type, p_offset, p_vaddr, _, p_filesz, p_memsz, p_flags, _ = p
        print('PT %d off 0x%X vaddr 0x%08X filesz 0x%X memsz 0x%X flags %d'
              % (p_type, p_offset, p_vaddr, p_filesz, p_memsz, p_flags))
        if p_type == 1 and p_flags & 1:
            text = (p_vaddr, d[p_offset:p_offset + p_filesz])
        if p_type == 1:
            assert p_vaddr + p_memsz <= lay['res_base'], 'a segment reaches the result region'
    funcs = sorted((v[0], v[1], n) for n, v in syms.items() if v[2] == 2)
    print('%d function symbols' % len(funcs))
    for k in lay['kernels'][:-1]:
        assert 'k_' + k['name'] in syms, k['name']
    try:
        import rabbitizer
    except ImportError:
        print('rabbitizer not available: no listing')
        return
    base, blob = text
    names = {v: n for v, s, n in funcs}
    tend = max(v + sz for v, sz, n in funcs)
    blob = blob[:tend - base]
    out = []
    for i in range(0, len(blob), 4):
        a = base + i
        w = struct.unpack_from('<I', blob, i)[0]
        if a in names:
            out.append('\n%s:' % names[a])
        ins = rabbitizer.Instruction(w, a, rabbitizer.InstrCategory.R5900)
        out.append('%08X %08X  %s' % (a, w, ins.disassemble()))
    lst = os.path.splitext(elf)[0] + '.lst'
    open(lst, 'w', newline='\n').write('\n'.join(out) + '\n')
    bad = [l for l in out if 'INVALID' in l.upper() or '.word' in l]
    print('listing %s (%d words, %d undecoded)' % (lst, len(blob) // 4, len(bad)))
    for l in bad[:20]:
        print('  undecoded: ' + l)


if __name__ == '__main__':
    main()
