#!/usr/bin/env python3
import struct, sys
V='build/win/Akkordfinder.vst3/Contents/x86_64-win/Akkordfinder.vst3'
data=open(V,'rb').read()
pe=struct.unpack_from('<I',data,0x3c)[0]
nsec=struct.unpack_from('<H',data,pe+6)[0]
opt=struct.unpack_from('<H',data,pe+20)[0]
sizeopt=struct.unpack_from('<H',data,pe+20)[0]
secoff=pe+24+sizeopt
# data directory 3 = exception (.pdata)
dir3_rva, dir3_sz = struct.unpack_from('<II', data, pe+24+112+3*8)
sec=[]
for i in range(nsec):
    p=secoff+i*40
    name=data[p:p+8].rstrip(b'\0').decode('latin1')
    vsize,vaddr,rawsize,rawptr = struct.unpack_from('<IIII',data,p+8)
    sec.append((name,vaddr,vsize,rawptr,rawsize))
def r2off(r):
    for n,va,vs,rp,rs in sec:
        if va<=r<va+max(vs,rs): return rp+(r-va)
    raise KeyError(hex(r))
print('pdata rva',hex(dir3_rva),'size',hex(dir3_sz))
base=r2off(dir3_rva)
ents=[]
for i in range((len(data)-base-12)//12):
    b,e,u=struct.unpack_from('<III',data,base+i*12)
    ents.append((b,e,u))
ents.sort()
target=int(sys.argv[1],0) if len(sys.argv)>1 else 0x5c6e
for b,e,u in ents:
    if b<=target<e:
        print(f'FUNC start={b:#x} end={e:#x} size={e-b:#x} (contains {hex(target)})')
# also show neighboring functions around the area
print('functions in range 0x5000-0x7000:')
for b,e,u in ents:
    if 0x5000<=b<0x7000: print(f'  {b:#x} - {e:#x} size {e-b:#x}')
