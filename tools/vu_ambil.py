#!/usr/bin/env python3
"""Ambil program mikro VU dari data statis ELF (paket VIF MPG berurutan).
Hasil: daftar image [(alamat_awal_pasangan, (bawah,atas)...)]; dipakai vu_terjemah.py."""
import struct,sys
def ambil(path,mulai=0x5CDD00):
    b=open(path,'rb').read()[0x80:0x80+0x685880];n=len(b)//4;W=struct.unpack('<%dI'%n,b)
    i=(mulai-0x100000)//4;img=[];cur=None
    while i<n:
        w=W[i]
        if w>>24==0x4a and i%2==1 and (w&0xffff)<0x800:
            num=(w>>16)&255 or 256;ad=w&0xffff
            if ad+num<=0x800 and i+1+num*2<=n and all((W[i+2+2*k]>>25)&3==0 for k in range(num)):
                P=[(W[i+1+2*k],W[i+2+2*k]) for k in range(num)]
                if cur and cur[0]+len(cur[1])==ad and i-cur[2]<=4:cur[1]+=P;cur[2]=i+1+num*2;cur[3].append((ad,num))
                else:cur=[ad,P,i+1+num*2,[(ad,num)]];img.append(cur)
                i+=1+num*2;continue
        i+=1
    return [(a,tuple(p),c) for a,p,_,c in img]
if __name__=='__main__':
    I=ambil(sys.argv[1]);print(len(I),'image',sum(len(p) for _,p,_ in I),'pasangan',len({p for _,p,_ in I}),'unik')
