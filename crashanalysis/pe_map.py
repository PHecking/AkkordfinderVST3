#!/usr/bin/env python3
# PE-Helfer: Sektionen, Importe (Name <-> RVA-Slot), RVA->File-Offset.
import sys, struct

class PE:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        e = struct.unpack_from('<I', self.d, 0x3C)[0]
        assert self.d[e:e+4] == b'PE\0\0'
        machine, nsec, _, _, _, optsize, chars = struct.unpack_from('<HHIIIHH', self.d, e+4)
        opt = e + 24
        magic, = struct.unpack_from('<H', self.d, opt)
        self.imagebase, = struct.unpack_from('<Q', self.d, opt+24)
        secoff, sizeimage, _, rawoff, rawsize = struct.unpack_from('<IIIQI', self.d, opt+48)[:5]
        hdr2 = struct.unpack_from('<IIQII', self.d, opt+48)
        self.sizeofimage = struct.unpack_from('<I', self.d, opt+56)[0]
        self.nsec = nsec
        self.secs = []
        so = opt + optsize
        for i in range(nsec):
            p = so + i*40
            rawname = self.d[p:p+8].rstrip(b'\0')
            if rawname.startswith(b'/'):
                p2 = int(rawname[1:])
                end = self.d.index(b'\0', p2)
                name = self.d[p2:end].decode('latin-1')
            else:
                name = rawname.decode('latin-1')
            vsz, va, rsz, rptr = struct.unpack_from('<IIII', self.d, p+8)
            self.secs.append((name, va, vsz, rptr, rsz))
        # Data directories (PE32+ ab opt+112)
        ddoff = opt + 112
        self.dirs = [struct.unpack_from('<II', self.d, ddoff + i*8) for i in range(16)]
        self.imports = []   # (slot_rva, dll, name, ordinal)
        irva, isz = self.dirs[1]
        if irva:
            off = self.off_of(irva)
            i = 0
            while True:
                d = self.d[off + i*20: off + i*20+20]
                oft, wt, stamp, namerva, first = struct.unpack_from('<IIIII', d)
                if not oft and not namerva and not first: break
                dll = self.read_cstr(self.off_of(namerva))
                look = oft or first
                lo = self.off_of(look)
                j = 0
                while True:
                    q, = struct.unpack_from('<Q', self.d, lo + j*8)
                    if not q: break
                    if q >> 63:
                        self.imports.append((look + j*8, dll, None, q & 0xFFFF))
                    else:
                        hn = self.off_of(q & 0x7FFFFFFF) + 2
                        nm = self.read_cstr(hn)
                        self.imports.append((look + j*8, dll, nm, q & 0xFFFF))
                    j += 1
                i += 1

    def off_of(self, rva):
        for name, va, vsz, rptr, rsz in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return rptr + (rva - va)
        return rva

    def read_cstr(self, off):
        end = self.d.index(b'\0', off)
        return self.d[off:end].decode('utf-8', 'replace')

    def sec_of(self, rva):
        for name, va, vsz, rptr, rsz in self.secs:
            if va <= rva < va + vsz:
                return name, va, vsz
        return None, None, None

    def import_at(self, rva):
        for slot, dll, nm, ords in self.imports:
            if slot == rva:
                return dll, nm, ords
        return None

if __name__ == '__main__':
    pe = PE(sys.argv[1])
    print('sections:')
    for s in pe.secs: print(f'  {s[0]:<10} va {s[1]:#x} vsz {s[2]:#x} raw {s[3]:#x} rsz {s[4]:#x}')
    for rva in [int(a, 16) for a in sys.argv[2:]]:
        sec, va, vsz = pe.sec_of(rva)
        print(f'RVA {rva:#x}: section={sec}', end=' ')
        im = pe.import_at(rva)
        if im: print(f'IMPORT -> {im[0]} ! {im[1]}', end='')
        print()
