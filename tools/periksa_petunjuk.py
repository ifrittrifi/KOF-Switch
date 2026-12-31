#!/usr/bin/env python3
"""Cari alamat kode yang ditunjuk data / lui+addiu / j tetapi tidak punya fungsi di tabel.
Pakai: periksa_petunjuk.py ELF_TERPISAH GEN  -> daftar alamat (stdout)"""
import re,struct,sys
b=open(sys.argv[1],'rb').read();sh,=struct.unpack_from('<I',b,32)
def sec(i):return struct.unpack_from('<10I',b,sh+40*i)
T,D=sec(2),sec(3);base,end=T[3],T[3]+T[5]
W=struct.unpack_from('<%dI'%(T[5]//4),b,T[4]);X=struct.unpack_from('<%dI'%(D[5]//4),b,D[4])
tab={int(a,16) for a in re.findall(r'// 0x([0-9a-f]+)',open(sys.argv[2]+'/register_functions.cpp').read())}
def awal(a):   # benar-benar awal fungsi: didahului jr ra / j + slot tunda (boleh nop)
    k=(a-base)//4-1
    while k>1 and W[k]==0:k-=1
    def pindah(w):return w>>26==2 or w>>16==0x1000 or (w>>26==0 and w&0x3f==8)   # j, b, jr
    if W[(a-base)//4]>>16==0x27bd and W[(a-base)//4]&0x8000:return True   # addiu sp,-n
    return k<2 or pindah(W[k-1]) or pindah(W[k])   # slot tunda berisi, atau slot tunda nop
c={}
for i,v in enumerate(X):
    if base<=v<end and not v&3:c.setdefault(v,set()).add('data')
hi={}
for i,w in enumerate(W):
    op=w>>26;rs=w>>21&31;rt=w>>16&31;im=w&0xffff
    if op==15:hi[rt]=(im<<16,i)
    elif op==9 and rs in hi and i-hi[rs][1]<24:
        v=hi[rs][0]+(im-65536 if im&0x8000 else im)
        if base<=v<end and not v&3:c.setdefault(v,set()).add('lui')
    elif op==2:
        v=(w&0x3ffffff)<<2
        if base<=v<end:c.setdefault(v,set()).add('j')
hil=[a for a in sorted(c) if a not in tab and awal(a) and W[(a-base)//4]]
for a in hil:print('0x%08X %s'%(a,','.join(sorted(c[a]))))
print('calon',len(c),'hilang',len(hil),file=sys.stderr)
