#!/usr/bin/env python3
"""Pisahkan section kode dan data pada ELF PS2 yang di-strip menjadi satu section.
Pakai: pisah_elf.py ASLI HASIL
Batas kode = akhir `jr ra` terakhir sebelum galat, dibulatkan ke 128 byte."""
import struct,sys
b=bytearray(open(sys.argv[1],'rb').read())
shoff,=struct.unpack_from('<I',b,32);n,=struct.unpack_from('<H',b,48)
S=[list(struct.unpack_from('<10I',b,shoff+40*i)) for i in range(n)]
i=max((i for i in range(n) if S[i][2]&4),key=lambda i:S[i][5]);s=S[i];base,off,size=s[3],s[4],s[5]
W=struct.unpack_from('<%dI'%(size//4),b,off)
# `jr ra` paling akhir yang masih rapat (jarak ke sebelumnya < 64 KB)
last=0
for k,w in enumerate(W):
    if w==0x03e00008:
        if last and (k-last)*4>0x10000:break
        last=k
end=((last+2)*4+127)&~127
names=b'\0.shstrtab\0.text\0.data\0.bss\0'
memsz=struct.unpack_from('<I',b,struct.unpack_from('<I',b,28)[0]+20)[0]
sec=[[0]*10,[1,3,0,0,0,len(names),0,0,1,0],[11,1,6,base,off,end,0,0,64,0],
     [17,1,3,base+end,off+end,size-end,0,0,64,0],[23,8,3,base+size,off+size,memsz-size,0,0,64,0]]
while len(b)%16:b.append(0)
sec[1][4]=len(b);b+=names
while len(b)%16:b.append(0)
struct.pack_into('<I',b,32,len(b));struct.pack_into('<HH',b,48,len(sec),1)
for x in sec:b+=struct.pack('<10I',*x)
open(sys.argv[2],'wb').write(b);print('kode 0x%X-0x%X, data sampai 0x%X, bss sampai 0x%X'%(base,base+end,base+size,base+memsz))
