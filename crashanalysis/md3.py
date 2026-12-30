#!/usr/bin/env python3
import sys, struct
from minidump.minidumpfile import MinidumpFile

REGOFF = dict(rax=0x78,rcx=0x80,rdx=0x88,rbx=0x90,rsp=0x98,rbp=0xa0,rsi=0xa8,rdi=0xb0,
              r8=0xb8,r9=0xc0,r10=0xc8,r11=0xd0,r12=0xd8,r13=0xe0,r14=0xe8,r15=0xf0,rip=0xf8)

CUR=None
def load(path):
    global CUR; CUR=path
    md = MinidumpFile.parse(path)
    reader = md.get_reader()
    mods = []
    for m in md.modules.modules:
        mods.append((m.baseaddress, m.endaddress, m.name))
    return md, reader, mods

def mod_of(mods, a):
    for b,e,n in mods:
        if b <= a < e: return b,e,n
    return None

def ctx_of(reader, loc):
    f = open(CUR,'rb'); f.seek(loc.Rva); data = f.read(loc.DataSize); f.close()
    r = {}
    for k,off in REGOFF.items():
        r[k] = struct.unpack_from('<Q', data, off)[0]
    return r

def scan_stack(reader, mods, rsp, rbp, limit=0x2000):
    # scan stack memory for values pointing into module text
    hits = []
    for i in range(0, limit, 8):
        try:
            data = reader.read(rsp + i, 8)
        except Exception:
            break
        if not data: break
        v = struct.unpack('<Q', data)[0]
        m = mod_of(mods, v)
        if m and 'kkord' in m[2]:
            hits.append((rsp+i, v - m[0], m[0]))
    return hits

for path in sys.argv[1:]:
    print('='*70); print(path)
    md, reader, mods = load(path)
    exc = md.exception
    for rec in exc.exception_records:
        er = rec.ExceptionRecord
        tid = rec.ThreadId
        ip = er.ExceptionAddress
        m = mod_of(mods, ip)
        print(f'Thread {tid:#x} code {er.ExceptionCode} addr {ip:#x} info {[hex(x) for x in er.ExceptionInformation]}')
        if m: print(f'  IP module {m[2]} base {m[0]:#x} RVA {ip-m[0]:#x}')
        ctx = ctx_of(reader, rec.ThreadContext)
        for k in ['rip','rax','rbx','rcx','rdx','rsi','rdi','rbp','rsp','r8','r9','r10','r11','r12','r13','r14','r15']:
            mm = mod_of(mods, ctx[k])
            tag = f'  <- {mm[2].split(chr(92))[-1]}+{ctx[k]-mm[0]:#x}' if mm else ''
            print(f'  {k:>4} = {ctx[k]:#018x}{tag}')
        # stack scan
        print('  -- stack return-address candidates (our module) --')
        for sp, rva, base in scan_stack(reader, mods, ctx['rsp'], ctx['rbp']):
            print(f'   [rsp+{sp-ctx["rsp"]:#x}] -> our module RVA {rva:#x}')
