"""Minimal PE header parsing: sections, imports, relocations, Rich header."""
import struct, sys, hashlib, datetime

path = sys.argv[1]
data = open(path, 'rb').read()
print("file:", path, "size:", len(data))
print("sha256:", hashlib.sha256(data).hexdigest())
pe = struct.unpack_from('<I', data, 0x3C)[0]
assert data[pe:pe+4] == b'PE\0\0'
machine, nsec, ts, _, _, optsz, chars = struct.unpack_from('<HHIIIHH', data, pe+4)
print(f"machine=0x{machine:x} sections={nsec} timestamp={datetime.datetime.utcfromtimestamp(ts)} chars=0x{chars:x}")
opt = pe + 24
magic, majlink, minlink = struct.unpack_from('<HBB', data, opt)
print(f"optmagic=0x{magic:x} linker={majlink}.{minlink}")
entry, = struct.unpack_from('<I', data, opt+16)
imagebase, = struct.unpack_from('<I', data, opt+28)
print(f"imagebase=0x{imagebase:x} entry=0x{imagebase+entry:x}")
nrva = struct.unpack_from('<I', data, opt+92)[0]
dirs = [struct.unpack_from('<II', data, opt+96+8*i) for i in range(nrva)]
names = ['export','import','resource','exception','security','reloc','debug','arch','globalptr','tls','loadcfg','boundimp','iat','delayimp','clr','res']
for i,(rva,sz) in enumerate(dirs):
    if sz: print(f"  dir {names[i]:9s} rva=0x{rva:x} size=0x{sz:x}")
sec = opt + optsz
secs = []
for i in range(nsec):
    n, vsz, va, rsz, raw = struct.unpack_from('<8sIIII', data, sec+40*i)
    ch, = struct.unpack_from('<I', data, sec+40*i+36)
    secs.append((n.rstrip(b'\0').decode(errors='replace'), va, vsz, raw, rsz))
    print(f"  section {secs[-1][0]:8s} va=0x{imagebase+va:x} vsize=0x{vsz:x} raw=0x{raw:x} rsize=0x{rsz:x} ch=0x{ch:x}")
def rva2off(rva):
    for n,va,vsz,raw,rsz in secs:
        if va <= rva < va+max(vsz,rsz): return rva-va+raw
# Rich header
ri = data.find(b'Rich', 0x80, pe)
if ri > 0:
    key = data[ri+4:ri+8]
    dec = bytes(b ^ key[i%4] for i,b in enumerate(data[0x80:ri]))
    if dec[:4] == b'DanS':
        print("Rich header:")
        for i in range(16, len(dec), 8):
            compid, cnt = struct.unpack_from('<II', dec, i)
            print(f"  prodid={compid>>16:3d} build={compid&0xffff:5d} count={cnt}")
else:
    print("Rich header: none")
# imports
irva, isz = dirs[1]
off = rva2off(irva)
print("imports:")
while True:
    oft, _, _, nm, ft = struct.unpack_from('<IIIII', data, off)
    if nm == 0: break
    no = rva2off(nm); dll = data[no:data.index(b'\0', no)].decode()
    cnt = 0; t = rva2off(oft or ft)
    while struct.unpack_from('<I', data, t)[0]: cnt += 1; t += 4
    print(f"  {dll}: {cnt} funcs")
    off += 20
