#!/usr/bin/env python3
# Zeigt zu jedem intakten Dump: Register als RVA, Objekt-Speicher um rdi/rdx-Objekte,
# und versucht VMT-Zeiger dem Modul-.rdata zuzuordnen.
import sys, struct
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from md4 import MD, ctx

MOD = 'Akkordfinder.vst3'

def hexdump(d, base, n=96):
    for off in range(0, n, 16):
        row = d[off:off+16]
        qs = ' '.join(f'{struct.unpack_from("<Q", d, off+j)[0]:#018x}' for j in (0, 8) if off+j+8 <= len(row))
        print(f'    {base+off:#x}: {qs}')

def main():
    for path in sys.argv[1:]:
        md = MD(path)
        tid, code, addr, info, crva, csz = md.exc
        r = ctx(md, crva)
        ak = [m for m in md.mods if m[2].lower().endswith('akkordfinder.vst3')]
        if not ak:
            print(path, 'akf module not loaded!?'); continue
        b, e, name, ts, cs = ak[0]
        print('=' * 70); print(path); print(f'{MOD} base {b:#x} size {e-b:#x}')
        print(f'rip RVA {addr-b:#x}')
        for k in ('rax','rbx','rcx','rdx','rsi','rdi','rbp','r8','r9','r12','r13','r14','r15'):
            v = r[k]
            if b <= v < e: print(f'  {k} = RVA {v-b:#x}')
        for reg in ('rdi', 'rax'):
            v = r[reg]
            blob = md.read(v, 96)
            print(f'  memory at {reg}={v:#x}:')
            if blob: hexdump(blob, v)
            else: print('    (not captured)')

if __name__ == '__main__':
    main()
