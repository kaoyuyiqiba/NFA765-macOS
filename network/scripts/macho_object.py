# Mach-O object reader derived from f0xeri/qwz-macos kc-abi.py (GPL-2.0-only).
import struct
def macho_object(path):
    """Sections, symbols and relocations of a 64-bit MH_OBJECT (our probe)."""
    d = open(path, 'rb').read()
    _mg, _ct, _st, _ft, ncmds, _sz, _fl, _r = struct.unpack_from('<IiiIIIII', d, 0)
    p, sects, syms = 32, [], []
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', d, p)
        if cmd == 0x19:
            nsects = struct.unpack_from('<I', d, p + 64)[0]
            for k in range(nsects):
                q = p + 72 + 80 * k
                sn, sg = d[q:q + 16].rstrip(b'\0').decode(), d[q + 16:q + 32].rstrip(b'\0').decode()
                addr, sz, off, _al, reloff, nreloc = struct.unpack_from('<QQIIII', d, q + 32)
                sects.append({'name': (sg, sn), 'addr': addr, 'size': sz, 'off': off,
                              'reloff': reloff, 'nreloc': nreloc})
        elif cmd == 0x2:
            symoff, nsyms, stroff, _ss = struct.unpack_from('<IIII', d, p + 8)
            for i in range(nsyms):
                strx, typ, sect, _desc, value = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                e = d.index(b'\0', stroff + strx)
                syms.append((d[stroff + strx:e].decode(), typ, sect, value))
        p += size
    for sc in sects:
        rel = {}
        for i in range(sc['nreloc']):
            addr, info = struct.unpack_from('<iI', d, sc['reloff'] + 8 * i)
            if info >> 27 & 1:                                  # r_extern
                rel[addr] = syms[info & 0xffffff][0]
        sc['rel'] = rel
    return d, sects, syms

