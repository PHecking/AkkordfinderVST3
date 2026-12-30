#!/usr/bin/env python3
# Stack-Scan ueber MemoryList: finde das Segment, das rsp enthaelt, und suche von rsp
# aufwaerts alle 8-Zeiler, die in einen Modul-Codesegment (Image-Range) zeigen = Rueckadressen.
# Zusatz: -w window (Bytes ab rsp, Default 0x10000), Segment-Dump-Modus mit -s.
import sys, struct
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from md4 import MD, ctx

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    win = 0x10000
    if '-w' in sys.argv:
        win = int(sys.argv[sys.argv.index('-w') + 1], 0)
    path = args[0]
    md = MD(path)
    tid, code, addr, info, crva, csz = md.exc
    r = ctx(md, crva)
    print(f'{path}\nexception tid {tid:#x} rip {addr:#x} rsp {r["rsp"]:#x}')

    # MemoryInfo: Schutz/Lage um rsp
    for b, rsz, ab, ap, state, prot, atype in md.meminfo:
        if b <= r['rsp'] < b + rsz:
            print(f'meminfo around rsp: base {b:#x} size {rsz:#x} prot {prot:#x} state {state:#x} type {atype:#x}')

    seg = None
    for sa, sz, mrva in md.segs:
        if sa <= r['rsp'] < sa + sz:
            seg = (sa, sz, mrva); break
    if not seg:
        print('NO MemoryList segment contains rsp! Segments:')
        for sa, sz, mrva in md.segs[:40]:
            print(f'  {sa:#x} size {sz:#x}')
        return

    sa, sz, mrva = seg
    if mrva + sz > len(md.d):
        print(f'WARNUNG: Dump getruenkt – Segment-RVA {mrva:#x}+{sz:#x} liegt ueber Dateiende {len(md.d):#x}; keine Stack-Daten!')
        return
    print(f'stack segment {sa:#x} size {sz:#x}, rsp offset {r["rsp"]-sa:#x}')
    start = r['rsp']
    end = min(sa + sz, start + win)
    print(f'-- return-address candidates in [{start:#x}..{end:#x}) --')
    n = 0
    for a in range(start, end - 7, 8):
        v = struct.unpack_from('<Q', md.d, mrva + (a - sa))[0]
        m = md.mod_of(v)
        if not m:
            continue
        b, e, name, ts, cs = m
        nm = name.split('\\')[-1]
        if nm.lower().startswith('api-ms'):
            continue
        rva = v - b
        # nur Text: >=0x1000 und unterhalb grober Imagegroesse (kein IAT/Data)
        if rva < 0x1000:
            continue
        print(f'  {a:#x} (rsp+{a-start:#x}) -> {nm}+{rva:#x}')
        n += 1
    print(f'({n} candidates)')

if __name__ == '__main__':
    main()
