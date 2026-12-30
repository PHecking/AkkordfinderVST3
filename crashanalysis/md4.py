#!/usr/bin/env python3
# Robuster roher Minidump-Parser: Header -> Streams (ThreadList, ModuleList, Exception,
# MemoryList, MemoryInfoList, UnloadedModule). Gibt Exception-Kontext + Stack-Scan zurueck.
import sys, struct

class MD:
    def __init__(self, path):
        self.f = open(path, 'rb'); self.d = self.f.read()
        assert self.d[:4] == b'MDMP'
        nstreams, rva = struct.unpack_from('<II', self.d, 8)  # Count@8, DirRva@12 (Version nur 2B+Impl2B!)
        self.streams = {}
        for i in range(nstreams):
            t, size, drva = struct.unpack_from('<III', self.d, rva + i * 12)
            self.streams[t] = (drva, size)
        self.mods = []           # (base, end, name, ts, csum)
        self.unloaded = []       # (base, end, ts, csum)
        self.threads = {}        # tid -> (stack_lo, stack_hi, ctx_rva, ctx_size)
        self.segs = []           # (start, size, rva) memory list
        self.meminfo = []        # (base, region_size, alloc_base, alloc_prot, state, protect, type)
        self.exc = None          # (tid, code, addr, info[15], ctx_rva, ctx_size)
        self._parse()

    def cstr(self, off):
        ln, = struct.unpack_from('<I', self.d, off)
        return self.d[off + 4:off + 4 + ln].decode('utf-16-le', 'ignore')

    def _parse(self):
        if 4 in self.streams:  # ModuleList
            d, _ = self.streams[4]; n, = struct.unpack_from('<I', self.d, d)
            for i in range(n):
                p = d + 4 + i * 108
                base, size, nname, ts, csum, pdt, pms, ps, vs, ctf = struct.unpack_from('<QIIIIIIIIIH', self.d, p) if False else (0,)*10
                base, size, csum, ts, nname = struct.unpack_from('<QIIII', self.d, p)
                self.mods.append((base, base + size, self.cstr(nname), ts, csum))
        if 14 in self.streams:  # UnloadedModuleList
            d, _ = self.streams[14]
            esz, n = struct.unpack_from('<IQ', self.d, d + 8)
            if esz >= 24 and n < 100000 and d + 24 + n * esz <= len(self.d) + 8:
                for i in range(n):
                    p = d + 24 + i * esz
                    base, size, csum, ts = struct.unpack_from('<QIII', self.d, p)
                    self.unloaded.append((base, base + size, ts, csum))
        if 4 - 1 in self.streams: pass
        if 3 in self.streams:  # ThreadList (Microsoft-Layout, 48 B)
            d, _ = self.streams[3]; n, = struct.unpack_from('<I', self.d, d)
            for i in range(n):
                p = d + 4 + i * 48
                tid = struct.unpack_from('<I', self.d, p)[0]
                slo, ssize, srva = struct.unpack_from('<QII', self.d, p + 16)
                self.threads[tid] = (slo, slo + ssize, None, None)
        if 6 in self.streams:  # Exception
            d, _ = self.streams[6]; n, = struct.unpack_from('<I', self.d, d)
            p = d
            tid, code = struct.unpack_from('<II', self.d, p)      # tid@0, code@8
            code, = struct.unpack_from('<I', self.d, p + 8)
            addr, = struct.unpack_from('<Q', self.d, p + 24)
            info = list(struct.unpack_from('<15Q', self.d, p + 40))
            ctx_sz, ctx_rva = struct.unpack_from('<II', self.d, p + 160)
            self.exc = (tid, code, addr, info, ctx_rva, ctx_sz)
        if 5 in self.streams:  # MemoryList
            d, _ = self.streams[5]; n, = struct.unpack_from('<I', self.d, d)
            self.segs = []
            for i in range(n):
                sa, size, mrva = struct.unpack_from('<QII', self.d, d + 4 + i * 16)
                self.segs.append((sa, size, mrva))
        if 16 in self.streams:  # MemoryInfoList
            d, _ = self.streams[16]
            esz, n = struct.unpack_from('<QQ', self.d, d + 8)
            for i in range(n):
                p = d + 24 + i * esz
                base, alloc, rsize, state, prot, atype = struct.unpack_from('<QQQIII', self.d, p)
                # layout: base(8) alloc(8) allocprot(4) align4 rsize(8) state(4) prot(4) type(4) align(4)
                base, alloc, aprot, rsize, state, prot, atype = struct.unpack_from('<QQI8xIII', self.d, p) if False else (0,)*7
                base, alloc = struct.unpack_from('<QQ', self.d, p)
                aprot, = struct.unpack_from('<I', self.d, p + 16)
                rsize, = struct.unpack_from('<Q', self.d, p + 24)
                state, prot, atype = struct.unpack_from('<III', self.d, p + 32)
                self.meminfo.append((base, rsize, alloc, aprot, state, prot, atype))

    def mod_of(self, a):
        for b, e, n, ts, cs in self.mods:
            if b <= a < e: return b, e, n, ts, cs
        return None

    def read(self, addr, size):
        for sa, sz, mrva in self.segs:
            if sa <= addr and addr + size <= sa + sz:
                return self.d[mrva + (addr - sa): mrva + (addr - sa) + size]
        return None

REGOFF = dict(rax=0x78, rcx=0x80, rdx=0x88, rbx=0x90, rsp=0x98, rbp=0xa0, rsi=0xa8, rdi=0xb0,
              r8=0xb8, r9=0xc0, r10=0xc8, r11=0xd0, r12=0xd8, r13=0xe0, r14=0xe8, r15=0xf0, rip=0xf8)

def ctx(md, rva):
    return {k: struct.unpack_from('<Q', md.d, rva + o)[0] for k, o in REGOFF.items()}

if __name__ == '__main__':
    for path in sys.argv[1:]:
        print('=' * 70); print(path)
        md = MD(path)
        tid, code, addr, info, crva, csz = md.exc
        m = md.mod_of(addr)
        print(f'thread {tid:#x} code {code:#x} excaddr {addr:#x}' + (f'  RVA {addr - m[0]:#x} in {m[2]}' if m else '  (outside modules)'))
        print('  info', [hex(x) for x in info[:3]])
        r = ctx(md, crva)
        for k in ['rip', 'rax', 'rbx', 'rcx', 'rdx', 'rsi', 'rdi', 'rbp', 'rsp', 'r8', 'r9', 'r12', 'r13', 'r14', 'r15']:
            mm = md.mod_of(r[k])
            print(f'  {k:>4} = {r[k]:#018x}' + (f'   <- {mm[2].split(chr(92))[-1]}+{r[k]-mm[0]:#x}' if mm else ''))
        slo, shi, _, _ = md.threads[tid]
        print(f'  thread stack range {slo:#x}-{shi:#x}; rsp inside: {slo <= r["rsp"] < shi}')
        print('  -- code pointers on stack --')
        blob = md.read(slo, min(shi - slo, 0x8000)) or b''
        for i in range(0, len(blob) - 7, 8):
            v = struct.unpack_from('<Q', blob, i)[0]
            mm = md.mod_of(v)
            if mm and v - mm[0] >= 0x1000:
                nm = mm[2].split('\\')[-1]
                if not nm.lower().startswith('api-ms'):
                    print(f'   [rsp{(v and 0) or slo + i - r["rsp"]:+#x}] {nm}+{v - mm[0]:#x}')
        if md.unloaded:
            print('  -- unloaded modules (last 12) --')
            for b, e, ts, cs in md.unloaded[-12:]:
                print(f'   {b:#x}-{e:#x} ts {ts:#x} csum {cs:#x}')
