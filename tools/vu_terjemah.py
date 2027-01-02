#!/usr/bin/env python3
"""Terjemahkan semua program mikro VU1 di ELF menjadi C++.  Pakai: vu_terjemah.py ELF FOLDER_HASIL"""
import os,re,sys,struct
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from vu_ambil import ambil
BC='xyzw'
def s11(v):v&=0x7ff;return v-0x800 if v&0x400 else v
# Awal kumpulan pada program terberat -> fungsi yang mengerjakannya langsung (runtime/kof_asli.cpp) dan tujuan setelahnya.
ASLI={(42,0x33):('kofAsliPanggung',0x72b),(68,0x27):('kofAsliKulit',0x5ad)};ASLI_ADA=set()
# Alamat memori data: register + ofset. Register 0 berarti alamat tetap, dibungkus di sini.
def AL(r,im):
    if not r:return '%d, 0'%(im&0x3ff)
    b,o=SIM.get(r,('i%d'%r,0));return '%s, %d'%(b,o+im)
# Register yang hanya maju/mundur tetap di dalam blok: nilainya = salinan awal + ofset. Semua aksesnya memakai satu dasar.
SIM={}
class Ins:pass
def bawah(l):
    """-> Ins: jenis, baca vf {reg:lanes}, tulis vf (reg,lanes,lat), baca/tulis vi, kode"""
    o=Ins();o.k='nop';o.rf={};o.wf=None;o.ri=set();o.wi=None;o.tunda=False;o.lat=1;o.imm=0
    if l in(0,0x8000033c):return o
    h=l>>25;ft=l>>16&31;fs=l>>11&31;it=ft&15;is_=fs&15;id_=l>>6&15;d=l>>21&15;im=s11(l)
    o.d=d;o.ft=ft;o.fs=fs;o.it=it;o.is_=is_;o.id_=id_;o.im=im;o.fsf=l>>21&3;o.ftf=l>>23&3;o.l=l
    comp=0 if d&8 else 1 if d&4 else 2 if d&2 else 3;o.comp=comp
    if h==0x00:o.k='lq';o.ri={is_};o.wf=(ft,d,4)
    elif h==0x01:o.k='sq';o.ri={it};o.rf={fs:d}
    elif h==0x04:o.k='ilw';o.ri={is_};o.wi=it;o.lat=4
    elif h==0x05:o.k='isw';o.ri={is_,it}
    elif h in(8,9):
        o.k='iaddi';o.imm=(l&0x7ff)|(l>>10&0x7800);o.imm=o.imm if h==8 else -o.imm;o.ri={is_};o.wi=it;o.tunda=True
    elif h==0x11:o.k='fcset';o.imm=l&0xffffff
    elif h==0x12:o.k='fcand';o.imm=l&0xffffff;o.wi=1
    elif h==0x13:o.k='fcor';o.imm=l&0xffffff;o.wi=1
    elif h==0x10:o.k='fceq';o.imm=l&0xffffff;o.wi=1
    elif h==0x1c:o.k='fcget';o.wi=it
    elif h==0x1a:o.k='fmand';o.ri={is_};o.wi=it
    elif h==0x20:o.k='b'
    elif h==0x21:o.k='bal';o.wi=it
    elif h==0x24:o.k='jr';o.ri={is_}
    elif h==0x25:o.k='jalr';o.ri={is_};o.wi=it
    elif h in(0x28,0x29):o.k='ib';o.op='==' if h==0x28 else '!=';o.ri={is_,it}
    elif h in(0x2c,0x2d,0x2e,0x2f):o.k='ibz';o.op={0x2c:'<',0x2d:'>',0x2e:'<=',0x2f:'>='}[h];o.ri={is_}
    elif h==0x40:
        f=l&63
        if f in(0x30,0x31,0x34,0x35):o.k='ialu';o.op={0x30:'+',0x31:'-',0x34:'&',0x35:'|'}[f];o.ri={is_,it};o.wi=id_;o.tunda=True
        elif f==0x32:
            o.k='iaddi';v=l>>6&31;o.imm=v-32 if v&16 else v;o.ri={is_};o.wi=it;o.tunda=True
        elif f>=0x3c:
            g=(l&3)|(l>>4&0x7c);o.g=g
            if g==0x30:o.k='move';o.rf={fs:d};o.wf=(ft,d,4)
            elif g==0x31:o.k='mr32';o.rf={fs:15};o.wf=(ft,d,4)
            elif g in(0x34,0x36):o.k='lqi' if g==0x34 else 'lqd';o.ri={is_};o.wi=is_;o.wf=(ft,d,4);o.tunda=True
            elif g in(0x35,0x37):o.k='sqi' if g==0x35 else 'sqd';o.ri={it};o.wi=it;o.rf={fs:d};o.tunda=True
            elif g==0x38:o.k='div';o.rf={fs:8>>o.fsf};o.rf[ft]=o.rf.get(ft,0)|8>>o.ftf
            elif g==0x39:o.k='sqrt';o.rf={ft:8>>o.ftf}
            elif g==0x3a:o.k='rsqrt';o.rf={fs:8>>o.fsf};o.rf[ft]=o.rf.get(ft,0)|8>>o.ftf
            elif g==0x3b:o.k='waitq'
            elif g==0x3c:o.k='mtir';o.rf={fs:8>>o.fsf};o.wi=it;o.tunda=True
            elif g==0x3d:o.k='mfir';o.ri={is_};o.wf=(ft,d,4)
            elif g==0x3e:o.k='ilwr';o.ri={is_};o.wi=it;o.lat=4
            elif g==0x3f:o.k='iswr';o.ri={is_,it}
            elif g==0x64:o.k='mfp';o.wf=(ft,d,4)
            elif g==0x68:o.k='xtop';o.wi=it
            elif g==0x69:o.k='xitop';o.wi=it
            elif g==0x6c:o.k='xgkick';o.ri={is_}
            elif g in(0x70,0x71,0x72,0x73,0x76,0x77,0x78,0x7a):o.k='efu';o.rf={fs:15 if g==0x76 else 14 if g<0x74 else 8>>o.fsf}
            elif g==0x7b:o.k='waitp'
            else:raise ValueError('bawah %08x'%l)
        else:raise ValueError('bawah %08x'%l)
    else:raise ValueError('bawah %08x'%l)
    o.ri.discard(0)
    if o.wi==0 :o.wi=None if o.k not in('sqi','lqi','sqd','lqd') else None
    if o.wf and o.wf[0]==0:o.wf=None
    if o.wf and o.wf[1]==0:o.wf=None
    return o
def atas(u):
    o=Ins();o.k='nop';o.rf={};o.wf=None;o.acc=False;o.racc=False;o.flag=False;o.q=False;o.expr=None
    f=u&63;ft=u>>16&31;fs=u>>11&31;fd=u>>6&31;d=u>>21&15;o.d=d;o.fs=fs;o.ft=ft
    S='f%d'%fs;T='f%d'%ft
    def B(k):return 'bc<%d>(%s)'%(k,T)
    def fmac(op,rhs,lt):
        o.k='fmac';o.flag=d!=0;o.rf={fs:d}
        for r,l in lt.items():o.rf[r]=o.rf.get(r,0)|l
        o.expr={'add':'%s + %s','sub':'%s - %s','mul':'%s * %s','madd':'acc + %s * %s','msub':'acc - %s * %s'}[op]%(S,rhs)
        o.racc=op in('madd','msub')
    if f<0x10:fmac(('add','sub','madd','msub')[f>>2],B(f&3),{ft:8>>(f&3)});o.wf=fd
    elif f<0x18:o.k='mm';o.rf={fs:d};o.rf[ft]=o.rf.get(ft,0)|8>>(f&3);o.expr='%s<%d>(%s, %s)'%('maks' if f<0x14 else 'mini',d,S,B(f&3));o.wf=fd
    elif f<0x1c:fmac('mul',B(f&3),{ft:8>>(f&3)});o.wf=fd
    elif f==0x1c:fmac('mul','v1(q)',{});o.q=True;o.wf=fd
    elif f in(0x1d,0x1f):o.k='mm';o.rf={fs:d};o.expr='%s<%d>(%s, v1(I))'%('maks' if f==0x1d else 'mini',d,S);o.wf=fd
    elif f==0x1e:fmac('mul','v1(I)',{});o.wf=fd
    elif f<0x28:
        op=('add','madd','add','madd','sub','msub','sub','msub')[f-0x20];q=not f&2
        fmac(op,'v1(q)' if q else 'v1(I)',{});o.q=q;o.wf=fd
    elif f in(0x28,0x29,0x2a,0x2c,0x2d):fmac({0x28:'add',0x29:'madd',0x2a:'mul',0x2c:'sub',0x2d:'msub'}[f],T,{ft:d});o.wf=fd
    elif f in(0x2b,0x2f):o.k='mm';o.rf={fs:d};o.rf[ft]=o.rf.get(ft,0)|d;o.expr='%s<%d>(%s, %s)'%('maks' if f==0x2b else 'mini',d,S,T);o.wf=fd
    elif f==0x2e:fmac('mul',T,{ft:14});o.rf={fs:14};o.rf[ft]=14;o.expr='acc - opm(%s, %s)'%(S,T);o.racc=True;o.wf=fd
    elif f>=0x3c:
        g=(u&3)|(u>>4&0x7c)
        if g<0x10:fmac(('add','sub','madd','msub')[g>>2],B(g&3),{ft:8>>(g&3)});o.acc=True
        elif g<0x14:o.k='mm';o.rf={fs:d};o.expr='itof(%s, %s)'%(S,('1.0f','0.0625f','0.000244140625f','0.000030517578125f')[g&3]);o.wf=ft
        elif g<0x18:o.k='mm';o.rf={fs:d};o.expr='ftoi(%s, %s)'%(S,('1.0f','16.0f','4096.0f','32768.0f')[g&3]);o.wf=ft
        elif g<0x1c:fmac('mul',B(g&3),{ft:8>>(g&3)});o.acc=True
        elif g==0x1c:fmac('mul','v1(q)',{});o.q=True;o.acc=True
        elif g==0x1d:o.k='mm';o.rf={fs:d};o.expr='mutlak(%s)'%S;o.wf=ft
        elif g==0x1e:fmac('mul','v1(I)',{});o.acc=True
        elif g==0x1f:o.k='clip';o.rf={fs:14};o.rf[ft]=o.rf.get(ft,0)|1
        elif 0x20<=g<0x28:
            op=('add','madd','add','madd','sub','msub','sub','msub')[g-0x20];q=not g&2
            fmac(op,'v1(q)' if q else 'v1(I)',{});o.q=q;o.acc=True
        elif g in(0x28,0x29,0x2a,0x2c,0x2d):fmac({0x28:'add',0x29:'madd',0x2a:'mul',0x2c:'sub',0x2d:'msub'}[g],T,{ft:d});o.acc=True
        elif g==0x2e:fmac('mul',T,{});o.rf={fs:14};o.rf[ft]=14;o.expr='opm(%s, %s)'%(S,T);o.acc=True
        elif g in(0x2f,0x30):pass
        else:raise ValueError('atas %08x'%u)
    else:raise ValueError('atas %08x'%u)
    if o.acc:o.wf=None
    if d==0 and o.k!='clip':o.k='nop';o.wf=None;o.acc=False;o.racc=False;o.flag=False;o.rf={};o.q=False
    return o
BR={'b','bal','jr','jalr','ib','ibz'}
PERLU_LUAR={'mac':False,'clip':False}     # ada titik masuk (program mana pun) yang membaca flag warisan
LAPOR={'mac':False,'clip':False}
# Kulit: matriks gabungan = jumlah 4 tulang x bobot, dihitung penuh untuk tiap titik walau bobotnya nol (7 dari 10 titik hanya
# memakai satu tulang). Blok seperti itu digandakan: bila bobot tulang 2-4 atau 3-4 nol, suku A + X*0 dihapus dan compiler ikut
# membuang muat dan jepit matriksnya. X selalu terbatas (sudah dijepit), jadi hasilnya sama.
def kulit(out,a):
    isi=out[a:];suku={};mati=set()
    def suku_(b):return re.match(r'(\s*const V4 ux = acc) \+ (?:jepit\()?f\d+\)? \* bc<([123])>\(f(\d+)\);$',b)
    for n,b in enumerate(isi):
        m=suku_(b)
        if m and m[3] not in mati:suku.setdefault(m[3],{}).setdefault(int(m[2]),[]).append(n)
        m=re.match(r'\s*f(\d+) = campur',b)
        if m:mati.add(m[1])
    calon=[r for r,x in suku.items() if all(len(x.get(c,()))>=3 for c in(1,2,3))]
    if len(calon)!=1:return
    r=calon[0];x=suku[r]
    def satu(t):                                    # bobot tulang pertama tepat 1: X * 1 = X
        t=list(t)
        for n,b in enumerate(t):
            if re.match(r'\s*f%s = campur'%r,b):break
            m=re.match(r'(\s*const V4 ux = (?:jepit\()?f\d+\)?) \* bc<0>\(f%s\);$'%r,b)
            if m:t[n]=m[1]+';'
        return t
    def tanpa(lajur):
        t=list(isi)
        for c in lajur:
            for n in x[c]:t[n]=suku_(t[n])[1]+';'
        return t
    del out[a:]
    if os.environ.get('KULIT'):out.extend(satu(tanpa((1,2,3))));return   # hanya untuk mengukur
    out.append('        const unsigned bobot = bobotNol(f%s);'%r)
    out.append('        if (bobot == 4) {');out.extend(satu(tanpa((1,2,3))))
    out.append('        } else if (bobot == 3) {');out.extend(tanpa((1,2,3)))
    out.append('        } else if (bobot == 2) {');out.extend(tanpa((2,3)))
    out.append('        } else {');out.extend(isi);out.append('        }')
def program(idx,A,P,entri):
    N=len(P);D=[]
    for l,u in P:
        I=u>>31
        D.append((bawah(0) if I else bawah(l),atas(u&0x7ffffff if False else u),I,u>>30&1,l))
    lead={0}|{e-A for e in entri if A<=e<A+N};succ={}
    for i,(lo,up,I,E,l) in enumerate(D):
        if lo.k in BR:
            lead.add(i+2)
            if lo.k in('b','bal','ib','ibz'):
                t=((A+i+1+lo.im)&0x7ff)-A
                if 0<=t<N:lead.add(t)
        if E:lead.add(i+2)
    lead={x for x in lead if 0<=x<N}
    # susun blok: daftar urutan pasangan + akhir
    blok=[];urut=sorted(lead)
    for b in urut:
        i=b;seq=[];akhir=None
        while 1:
            if i>=N:akhir=('keluar',i);break
            lo,up,I,E,l=D[i]
            if i!=b and i in lead:akhir=('jatuh',i);break
            seq.append(i)
            if lo.k in BR or E:
                if i+1<N:
                    seq.append(i+1)
                    if D[i+1][0].k in BR or D[i+1][3]:raise ValueError('cabang di slot tunda %x'%(A+i))
                akhir=('cabang' if lo.k in BR else 'selesai',i);break
            i+=1
        blok.append((b,seq,akhir))
    pos={b:k for k,(b,_,_) in enumerate(blok)}
    def suk(k):
        b,seq,(j,i)=blok[k]
        if j=='jatuh':return [pos[i]]
        if j=='cabang':
            lo=D[i][0];r=[]
            if D[i][3]:return []
            if lo.k in('b','bal','ib','ibz'):
                t=((A+i+1+lo.im)&0x7ff)-A
                if t in pos:r.append(pos[t])
            if lo.k in('ib','ibz') and i+2 in pos:r.append(pos[i+2])
            return r
        return []
    # waktu statis: bahaya VF/VI
    def jadwal(seq,masuk):
        siap=dict(masuk);t=0;off=[]
        for i in seq:
            lo,up,I,E,l=D[i];r=t
            for o in(lo,up):
                for g,ln in o.rf.items():
                    for c in range(4):
                        if ln&(8>>c):r=max(r,siap.get((g,c),0))
            for v in lo.ri:r=max(r,siap.get(('i',v),0))
            if lo.k in('div','sqrt','rsqrt','waitq'):r=max(r,siap.get('q',0))
            if lo.k in('efu','waitp'):r=max(r,siap.get('p',0))
            off.append(r)
            if lo.wf and not(up.wf==lo.wf[0]):
                for c in range(4):
                    if lo.wf[1]&(8>>c):siap[(lo.wf[0],c)]=r+lo.wf[2]
            if up.wf:
                for c in range(4):
                    if up.d&(8>>c):siap[(up.wf,c)]=r+4
            if lo.wi:siap[('i',lo.wi)]=r+lo.lat
            if lo.k in('div','sqrt'):siap['q']=r+7
            if lo.k=='rsqrt':siap['q']=r+13
            if lo.k=='efu':siap['p']=r+24
            t=r+1
        return off,t,{k:v-t for k,v in siap.items() if v>t}
    M=[{} for _ in blok]
    for _ in range(12):
        ubah=False
        for k in range(len(blok)):
            off,t,out=jadwal(blok[k][1],M[k])
            for z in suk(k):
                for key,v in out.items():
                    if v>M[z].get(key,0):M[z][key]=v;ubah=True
        if not ubah:break
    # Lajur "mentah" (dari memori/ftoi/VI) bisa berpola eksponen 255. Di VU itu angka biasa yang besar, di CPU ini
    # Inf/NaN (0 * NaN = NaN merusak vertex berbobot 0). Hanya lajur mentah yang dijepit; hasil FMAC selalu bersih.
    # Hidup mundur per lajur: HL = lajur yang masih dibaca (vf dan acc), RL = lajur yang pola bitnya masih dipakai mentah
    # (disimpan, dipindah, dibandingkan). Tanpa pembaca mentah, nilai cukup dijepit sekali saat ditulis.
    MENTAH=('sq','sqi','sqd','move','mr32','mtir')
    def pakai(i):
        lo,up=D[i][:2];h={};m={}
        for o in(lo,up):
            for r,ln in o.rf.items():h[r]=h.get(r,0)|ln
        if lo.k in MENTAH:
            for r,ln in lo.rf.items():m[r]=m.get(r,0)|ln
        if up.k=='clip' or up.k=='mm' and up.expr[:4]=='itof':      # itof membaca bilangan bulat
            for r,ln in up.rf.items():m[r]=m.get(r,0)|ln
        if up.racc:h['acc']=up.d
        return h,m
    PK=[pakai(i) for i in range(N)]
    adamentah={r for h,m in PK for r in m}
    def tulisan(i):
        lo,up=D[i][:2];t={}
        if lo.wf and up.wf!=lo.wf[0]:t[lo.wf[0]]=lo.wf[1]
        if up.wf:t[up.wf]=t.get(up.wf,0)|up.d
        if up.acc:t['acc']=up.d
        return t
    def mundur(jenis,luar_hidup):
        IN=[{} for _ in blok];SES={}
        ubah=True
        while ubah:
            ubah=False
            for k in range(len(blok)-1,-1,-1):
                b,seq,(j,i)=blok[k];lo=D[i][0] if i<N else None
                asing=j in('selesai','keluar') or j=='cabang' and (lo.k in('jr','jalr') or len(suk(k))<(2 if lo.k in('ib','ibz') else 1))
                v=dict(luar_hidup) if asing else {}
                for z in suk(k):
                    for r,ln in IN[z].items():v[r]=v.get(r,0)|ln
                for n in range(len(seq)-1,-1,-1):
                    SES[(k,n)]=dict(v)
                    for r,ln in tulisan(seq[n]).items():
                        if r in v:v[r]&=~ln
                    for r,ln in PK[seq[n]][jenis].items():v[r]=v.get(r,0)|ln
                v={r:ln for r,ln in v.items() if ln}
                if v!=IN[k]:IN[k]=v;ubah=True
        return SES
    HL=mundur(0,{**{r:15 for r in range(32)},'acc':15})
    RL=mundur(1,{r:15 for r in adamentah})
    BERSIH=set()                                   # (blok, urutan, 'lo'/'up'): tulisan ini dijepit
    def alir(kb,kotor,catat=None):
        k=dict(kotor)
        for n,i in enumerate(blok[kb][1]):
            lo,up,I,E,l=D[i]
            if catat is not None:catat[i]={r for o in(lo,up) for r,ln in o.rf.items() if k.get(r,0)&ln}
            baru={}
            if lo.wf and not up.wf==lo.wf[0]:
                r,d,_=lo.wf
                if lo.k in('move','mr32'):
                    z=k.get(lo.fs,0);z=(z<<1&15|z>>3) if lo.k=='mr32' else z
                else:z=0 if lo.k=='mfp' else 15
                if z&d and not RL[(kb,n)].get(r,0)&d:
                    z=0
                    if catat is not None:BERSIH.add((kb,n,'lo'))
                baru[r]=(k.get(r,0)&~d)|(z&d)
            if up.wf:
                z=up.d if up.expr.startswith('ftoi') else 0
                if z and not RL[(kb,n)].get(up.wf,0)&up.d:
                    z=0
                    if catat is not None:BERSIH.add((kb,n,'up'))
                baru[up.wf]=(k.get(up.wf,0)&~up.d)|z
            k.update(baru)
        k[0]=0;return k
    semua={r:15 for r in range(1,32) if r in adamentah}      # sisanya dijepit sekali di awal fungsi dan selalu bersih
    luar={0}|{e-A for e in entri}|{i+2 for i in range(N) if D[i][3] or D[i][0].k in('bal','jalr')}
    KT=[dict(semua) if blok[k][0] in luar else {} for k in range(len(blok))]
    antri=list(range(len(blok)))
    while antri:
        k=antri.pop();o=alir(k,KT[k])
        for z in suk(k):
            ubah=False
            for r,v in o.items():
                if v&~KT[z].get(r,0):KT[z][r]=KT[z].get(r,0)|v;ubah=True
            if ubah and z not in antri:antri.append(z)
    # pembaca flag yang tidak terselesaikan di dalam blok
    J=[jadwal(blok[k][1],M[k]) for k in range(len(blok))]
    def cari(seq,off,n,jenis):
        for m in range(n-1,-1,-1):
            lo,up=D[seq[m]][:2]
            ada=(up.flag if jenis=='mac' else (up.k=='clip' or lo.k=='fcset'))
            if ada and off[m]+4<=off[n]:return m
        return None
    perlu_mac=perlu_clip=False
    for k,(b,seq,_) in enumerate(blok):
        for n,i in enumerate(seq):
            kd=D[i][0].k
            if kd=='fmand' and cari(seq,J[k][0],n,'mac') is None:perlu_mac=True
            if kd in('fcand','fcor','fceq','fcget') and cari(seq,J[k][0],n,'clip') is None:perlu_clip=True
    # Flag lintas blok hanya perlu diantrekan bila ada pembaca yang bisa dicapai sebelum tertimpa flag yang sudah matang.
    def hidup(jenis,kunci):
        tulis=lambda i:(D[i][1].flag if jenis=='mac' else (D[i][1].k=='clip' or D[i][0].k=='fcset'))
        masuk=[False]*len(blok);keluar=[False]*len(blok);tembus=[]
        for k,(b,seq,_) in enumerate(blok):
            for n,i in enumerate(seq):
                if D[i][0].k in kunci and cari(seq,J[k][0],n,jenis) is None:masuk[k]=True
            tembus.append(not any(tulis(i) and J[k][0][n]+4<=J[k][1] for n,i in enumerate(seq)))
        while 1:
            lu=PERLU_LUAR[jenis] or any(masuk[k] for k in range(len(blok)) if blok[k][0] in luar);ubah=False
            for k in range(len(blok)):
                j,i=blok[k][2];lo=D[i][0] if i<N else None
                asing=j in('selesai','keluar') or j=='cabang' and (lo.k in('jr','jalr') or len(suk(k))<(2 if lo.k in('ib','ibz') else 1))
                o=(asing and lu) or any(masuk[z] for z in suk(k))
                if o!=keluar[k]:keluar[k]=o;ubah=True
                if o and tembus[k] and not masuk[k]:masuk[k]=True;ubah=True
            if not ubah:break
        if lu:LAPOR[jenis]=True
        LUAR[jenis]=lu
        return keluar
    LUAR={};hidup('mac',('fmand',));hidup('clip',('fcand','fcor','fceq','fcget'))
    # Flag yang harus masuk antrean: hanya bila ada jalur ke pembaca dinamis yang masih melihatnya, yaitu sebelum penulisan
    # berikutnya matang (4 siklus). Hasil per tulisan: 'dalam' (dibaca di blok ini) atau himpunan sisi keluar yang perlu.
    STALL=('div','sqrt','rsqrt','waitq','waitp')
    # Umur (siklus) tulisan clip terbaru di awal tiap blok, paling muda dari semua jalur; 4 = pasti sudah matang.
    # Bila yang terbaru sudah matang, pembaca cukup memakai cw: tidak perlu mencari di antrean.
    nulis=lambda i:D[i][1].k=='clip' or D[i][0].k=='fcset'
    UC=[0 if blok[k][0] in luar else 4 for k in range(len(blok))]
    def umur_akhir(k):
        off,T=J[k][:2];u=UC[k]+T
        for n,i in enumerate(blok[k][1]):
            if nulis(i):u=T-off[n]
        return min(u,4)
    ubah=True
    while ubah:
        ubah=False
        for k in range(len(blok)):
            a=umur_akhir(k)
            for z in suk(k):
                if a<UC[z]:UC[z]=a;ubah=True
    PAKAI_CW=set()
    for k in range(len(blok)):
        seq=blok[k][1];off=J[k][0]
        for n,i in enumerate(seq):
            if D[i][0].k in('fcand','fcor','fceq','fcget') and not any(nulis(x) for x in seq[:n]) and UC[k]+off[n]>=4:PAKAI_CW.add((k,n))
    def antrean(jenis):
        kunci=('fmand',) if jenis=='mac' else ('fcand','fcor','fceq','fcget')
        tulis=lambda i:(D[i][1].flag if jenis=='mac' else (D[i][1].k=='clip' or D[i][0].k=='fcset'))
        baca=[[D[i][0].k in kunci and (k,n) not in PAKAI_CW and cari(blok[k][1],J[k][0],n,jenis) is None for n,i in enumerate(blok[k][1])] for k in range(len(blok))]
        tul=[[bool(tulis(i)) for i in blok[k][1]] for k in range(len(blok))]
        def jalan(k,n0,u):
            # u = umur tulisan berikutnya pada awal (None = belum ada). -> (dibaca, umur di akhir atau 'mati')
            off,T=J[k][:2];dasar=None if u is None else -u
            for n in range(n0,len(off)):
                if dasar is not None and off[n]-dasar>=4:return False,'mati'
                if baca[k][n]:return True,None
                if tul[k][n] and dasar is None:dasar=off[n]
            if dasar is not None and T-dasar>=4:return False,'mati'
            return False,None if dasar is None else T-dasar
        def sisi(k):
            b,seq,(j,i)=blok[k]
            if j=='jatuh':return [pos[i]]
            if j=='keluar':return ['asing']
            lo,E=D[i][0],D[i][3]
            if E or j=='selesai':return ['selesai']
            def ke(t):
                t=((A+t)&0x7ff)-A;return pos.get(t,'asing')
            if lo.k in('b','bal'):return [ke(i+1+lo.im)]
            if lo.k in('jr','jalr'):return ['asing']
            return [ke(i+1+lo.im),ke(i+2)]
        memo={}
        def perlu(z,u):
            if z=='asing':return LUAR[jenis]
            if z=='selesai':return LUAR[jenis] and jenis=='mac' and u is None
            tumpuk=[(z,u)];lihat=set()
            while tumpuk:
                z,u=x=tumpuk.pop()
                if x in lihat:continue
                lihat.add(x)
                if z in('asing','selesai'):
                    if perlu(z,u):return True
                    continue
                r,v=jalan(z,0,u)
                if r:return True
                if v!='mati':tumpuk+=[(y,v) for y in sisi(z)]
            return False
        H={}
        for k in range(len(blok)):
            seq=blok[k][1]
            for n in range(len(seq)):
                if not tul[k][n]:continue
                r,v=jalan(k,n+1,None)
                if r:H[(k,n)]='dalam';continue
                if v=='mati':continue
                e={m for m,z in enumerate(sisi(k)) if memo.setdefault((z,v),None) or perlu(z,v)}
                if e:H[(k,n)]='dalam' if any(D[i][0].k in STALL for i in seq[n:]) else e
            d=[n for n in range(len(seq)) if H.get((k,n))=='dalam']
            if d:
                for n in range(d[-1]):
                    if (k,n) in H:H[(k,n)]='dalam'          # urutan antrean harus menurut waktu
        return H
    AM=antrean('mac');AC=antrean('clip')
    rf=set();wf=set();ri=set();wi=set();racc=wacc=False
    for lo,up,I,E,l in D:
        for o in(lo,up):rf|=set(o.rf)
        if lo.wf:wf.add(lo.wf[0]);rf.add(lo.wf[0])
        if up.wf:wf.add(up.wf);rf.add(up.wf)
        ri|=lo.ri
        if lo.wi:wi.add(lo.wi);ri.add(lo.wi)
    wf.discard(0)
    out=[];w=out.append
    w('uint32_t vu_g%d(KofVu &s, uint32_t pc)\n{'%idx)
    w('    uint8_t *const m = s.mem; V4 acc = s.acc; float q = s.q, qn = s.qn, I = s.i, p = s.p, pn = s.pn; int32_t cyc = s.cyc, qr = s.qr, pr = s.pr; uint32_t cw = s.cw, hasil;')
    w('    const V4 f0{0, 0, 0, 1};'+''.join(' V4 f%d = s.vf[%d];'%(r,r) for r in sorted(rf) if r))
    w('    const int32_t i0 = 0;'+''.join(' int32_t i%d = s.vi[%d];'%(r,r) for r in sorted(ri) if r))
    dipakai_fmac={r for h,m in PK for r in h if r!='acc'}
    w('    '+' '.join('f%d = jepit(f%d);'%(r,r) for r in sorted(rf) if r and r not in adamentah and r in dipakai_fmac))
    w('ulang:\n    switch (pc) {')
    for b,_,_ in blok:w('    case 0x%x: goto L%x;'%(A+b,A+b))
    w('    default: hasil = VU_ASING | pc; goto keluar;\n    }')
    def lompat(t):
        t=((A+t)&0x7ff)-A
        return 'goto L%x;'%(A+t) if t in pos else '{ hasil = VU_ASING | 0x%x; goto keluar; }'%((A+t)&0x7ff)
    for k,(b,seq,akhir) in enumerate(blok):
        jepit={};alir(k,KT[k],jepit)
        SIM.clear();off,T,_=J[k];w('L%x: {'%(A+b));tunda=None;kick=None;awal_isi=len(out)
        if (idx,A+b) in ASLI:
            nm,ke=ASLI[idx,A+b];assert ke-A in pos,(idx,ke);ASLI_ADA.add((idx,A+b));w('    if (%s(s, f2, f28, f29, f30, f31)) goto L%x;'%(nm,ke))
        def JF(r,i):return ('jepit(f%d)' if r in jepit[i] else 'f%d')%r
        dipakai=set()
        for n,i in enumerate(seq):
            if D[i][0].k=='fmand':
                m_=cari(seq,off,n,'mac')
                if m_ is not None:dipakai.add(m_)
        for n,i in enumerate(seq):
            lo,up,Ib,E,l=D[i];t='cyc + %d'%off[n] if off[n] else 'cyc'
            pre=[];post=[]
            br=lo.k in BR
            # --- bawah: hitung dulu dengan nilai lama
            L=lo.k
            maju=None                       # (tujuan, asal, tambahan)
            if L=='iaddi' and lo.is_:maju=(lo.wi,lo.is_,lo.imm)
            elif L in('lqi','sqi','lqd','sqd') and lo.wi:maju=(lo.wi,lo.wi,1 if L in('lqi','sqi') else -1)
            if maju:
                if maju[1] not in SIM:
                    w('        const int32_t b%d_%d = i%d;'%(maju[1],n,maju[1]));SIM[maju[1]]=('b%d_%d'%(maju[1],n),0)
                nb,no=SIM[maju[1]];sesudah=(nb,no+maju[2])
            if L=='lq':pre.append('const V4 lx = muat(m, %s);'%AL(lo.is_,lo.im))
            elif L=='sq':post.append('simpan<%d>(m, %s, lx);'%(lo.d,AL(lo.it,lo.im)));pre.append('const V4 lx = f%d;'%lo.fs)
            elif L=='ilw':pre.append('const int32_t ix = muati(m, %s, %d);'%(AL(lo.is_,lo.im),lo.comp))
            elif L=='isw':pre.append('simpan<%d>(m, %s, dari_int(i%d & 0xFFFF));'%(lo.d,AL(lo.is_,lo.im),lo.it))
            elif L=='iaddi':pre.append('const int32_t ix = i16(%s + %d);'%(sesudah if maju else ('i%d'%lo.is_,lo.imm)))
            elif L=='ialu':pre.append('const int32_t ix = i16(i%d %s i%d);'%(lo.is_,lo.op,lo.it))
            elif L=='fcset':pass
            elif L in('fcand','fcor','fceq','fcget'):
                m_=cari(seq,off,n,'clip');c='k_%d'%m_ if m_ is not None else 'cw' if (k,n) in PAKAI_CW else 'lihat(s.kv, s.kt, s.kk, %s)'%t
                pre.append('const int32_t ix = %s;'%({'fcand':'(%s & 0x%xu) != 0','fcor':'(%s | 0x%xu) == 0xFFFFFFu','fceq':'%s == 0x%xu'}[L]%(c,lo.imm) if L!='fcget' else '%s & 0xFFF'%c))
            elif L=='fmand':
                m_=cari(seq,off,n,'mac');c='m_%d'%m_ if m_ is not None else 'lihatm(s, %s)'%t
                pre.append('const int32_t ix = int32_t(%s & uint32_t(i%d & 0xFFFF));'%(c,lo.is_))
            elif L=='move':pre.append('const V4 lx = f%d;'%lo.fs)
            elif L=='mr32':pre.append('const V4 lx = __builtin_shufflevector(f%d, f%d, 1, 2, 3, 0);'%(lo.fs,lo.fs))
            elif L=='lqi':pre.append('const V4 lx = muat(m, %s); const int32_t ix = i16(%s + %d);'%((AL(lo.is_,0),)+(sesudah if maju else ('i%d'%lo.is_,1))))
            elif L=='lqd':pre.append('const int32_t ix = i16(%s + %d); const V4 lx = muat(m, %s);'%((sesudah if maju else ('i%d'%lo.is_,0))+(('%s, %d'%sesudah) if maju else 'ix, 0',)))
            elif L=='sqi':pre.append('const V4 lx = f%d; const int32_t ix = i16(%s + %d);'%((lo.fs,)+(sesudah if maju else ('i%d'%lo.it,1))));post.append('simpan<%d>(m, %s, lx);'%(lo.d,AL(lo.it,0)))
            elif L=='sqd':pre.append('const V4 lx = f%d; const int32_t ix = i16(%s + %d);'%((lo.fs,)+(sesudah if maju else ('i%d'%lo.it,0))));post.append('simpan<%d>(m, %s, lx);'%(lo.d,('%s, %d'%sesudah) if maju else 'ix, 0'))
            elif L in('div','sqrt','rsqrt'):
                pre.append('const float sx = %s[%d], tx = %s[%d];'%(JF(lo.fs,i),lo.fsf,JF(lo.ft,i),lo.ftf))
                post.append('if (qr - (%s) > 0) cyc = qr%s; q = qn; qn = %s; qr = %s + %d;'%(t,' - %d'%off[n] if off[n] else '',{'div':'bagi(sx, tx)','sqrt':'akar(tx)','rsqrt':'bagi_akar(sx, tx)'}[L],t,13 if L=='rsqrt' else 7))
            elif L=='waitq':post.append('if (qr - (%s) > 0) cyc = qr%s; q = qn;'%(t,' - %d'%off[n] if off[n] else ''))
            elif L=='mtir':pre.append('const int32_t ix = i16(((I4)f%d)[%d]);'%(lo.fs,lo.fsf))
            elif L=='mfir':pre.append('const V4 lx = dari_int(i%d);'%lo.is_)
            elif L=='ilwr':pre.append('const int32_t ix = muati(m, %s, %d);'%(AL(lo.is_,0),lo.comp))
            elif L=='iswr':pre.append('simpan<%d>(m, %s, dari_int(i%d & 0xFFFF));'%(lo.d,AL(lo.is_,0),lo.it))
            elif L=='mfp':pre.append('if (pr - (%s) <= 0) p = pn; const V4 lx = v1(p);'%t)
            elif L=='xtop':pre.append('const int32_t ix = int32_t(s.top & 0x3FF);')
            elif L=='xitop':pre.append('const int32_t ix = int32_t(s.itop & 0x3FF);')
            elif L=='xgkick':pre.append('kx%d = uint32_t(i%d) & 0xFFFF;'%(n,lo.is_))
            elif L=='efu':pre.append('const float ex = efu(0x%x, %s, %d);'%(lo.g,JF(lo.fs,i),lo.fsf));post.append('p = pn; pn = ex; pr = %s + %d;'%(t,{0x70:11,0x71:18,0x72:18,0x73:24,0x76:12,0x77:18,0x78:12,0x7a:12}[lo.g]))
            elif L=='waitp':post.append('if (pr - (%s) > 0) cyc = pr%s; p = pn;'%(t,' - %d'%off[n] if off[n] else ''))
            if br:
                # nilai lama VI bila ditulis tepat sebelum cabang
                lama=None
                if n>0:
                    pl=D[seq[n-1]][0]
                    if pl.tunda and pl.wi and pl.k not in():lama=pl.wi
                def bv(r):return 'sebelum' if r and r==lama else 'i%d'%r
                if L=='ib':w('        const bool ambil = int16_t(%s) %s int16_t(%s);'%(bv(lo.is_),lo.op,bv(lo.it)))
                elif L=='ibz':w('        const bool ambil = int16_t(%s) %s 0;'%(bv(lo.is_),lo.op))
                elif L in('jr','jalr'):w('        const uint32_t tuju = uint32_t(%s) & 0x7FF;'%bv(lo.is_))
                if L in('bal','jalr'):pre.append('const int32_t ix = 0x%x;'%(A+i+2))
            # simpan nilai lama untuk cabang berikutnya
            if n+1<len(seq) and D[seq[n+1]][0].k in BR and lo.tunda and lo.wi:w('        const int32_t sebelum = i%d;'%lo.wi)
            if up.q:w('        if (qr - (%s) <= 0) q = qn;'%t)
            if L=='xgkick':w('        uint32_t kx%d;'%n)
            fl=up.flag and (n in dipakai or (k,n) in AM)
            if isinstance(AM.get((k,n)),set):w('        V4 u_%d;'%n)
            if n in dipakai:w('        uint32_t m_%d;'%n)
            cl=up.k=='clip' or L=='fcset'
            if cl:w('        uint32_t k_%d;'%n)
            w('        { // %x'%(A+i))
            for x in pre:w('            '+x)
            if up.k in('fmac','mm'):
                ex=up.expr
                if jepit[i]&set(up.rf):
                    if not ex.startswith('itof'):ex=re.sub(r'\bf(\d+)\b',lambda z:'jepit(f%s)'%z[1] if int(z[1]) in jepit[i] else z[0],ex)
                w('            const V4 ux = %s;'%ex)
                if up.flag and fl:
                    e='macf<%d>(ux)'%up.d
                    if n in dipakai:
                        w('            m_%d = %s;'%(n,e));e='m_%d'%n
                    if isinstance(AM.get((k,n)),set):w('            u_%d = ux;'%n)
                    if AM.get((k,n))=='dalam':w('            antrem<%d>(s, ux, %s + 4);'%(up.d,t))
            if up.k=='clip':w('            cw = klip(cw, f%d, f%d);'%(up.fs,up.ft))
            if L=='fcset':w('            cw = 0x%x;'%lo.imm)
            if cl:
                w('            k_%d = cw;'%n)
                if AC.get((k,n))=='dalam':w('            antre(s.kv, s.kt, s.kk, cw, %s + 4);'%t)
            if lo.wf and not up.wf==lo.wf[0]:
                r,d_=lo.wf[:2];x='jepit(lx)' if (k,n,'lo') in BERSIH else 'lx'
                w('            f%d = campur<%d>(f%d, %s);'%(r,d_ if HL[(k,n)].get(r,0)&~d_ else 15,r,x))
            if up.acc:w('            acc = campur<%d>(acc, ux);'%(up.d if HL[(k,n)].get('acc',0)&~up.d else 15))
            elif up.wf:w('            f%d = campur<%d>(f%d, %s);'%(up.wf,up.d if HL[(k,n)].get(up.wf,0)&~up.d else 15,up.wf,'jepit(ux)' if (k,n,'up') in BERSIH else 'ux'))
            for x in post:w('            '+x)
            if lo.wi:
                w('            i%d = ix;'%lo.wi);SIM.pop(lo.wi,None)
                if maju:SIM[lo.wi]=sesudah
            if Ib:w('            I = %s;'%('std::bit_cast<float>(0x%08xu)'%l))
            w('        }')
            if kick is not None:w('        kofVuKick(s, kx%d);'%kick);kick=None   # satu pasangan setelah XGKICK
            if L=='xgkick':kick=n
        if kick is not None:w('        kofVuKick(s, kx%d);'%kick)
        if T:w('        cyc += %d;'%T)
        j,i=akhir
        def sisi_keluar(m):
            r=[]
            for n in range(len(seq)):
                if isinstance(AM.get((k,n)),set) and m in AM[(k,n)]:r.append('antrem<%d>(s, u_%d, cyc + %d);'%(D[seq[n]][1].d,n,off[n]+4-T))
                if isinstance(AC.get((k,n)),set) and m in AC[(k,n)]:r.append('antre(s.kv, s.kt, s.kk, k_%d, cyc + %d);'%(n,off[n]+4-T))
            return ' '.join(r)
        bercabang=j=='cabang' and D[i][0].k in('ib','ibz') and not D[i][3]
        if not bercabang:
            x=sisi_keluar(0)
            if x:w('        '+x)
        if j=='jatuh':w('        goto L%x;'%(A+i))
        elif j=='keluar':w('        hasil = VU_ASING | 0x%x; goto keluar;'%((A+i)&0x7ff))
        elif j=='selesai':w('        hasil = VU_SELESAI | 0x%x; goto keluar;'%((A+i+2)&0x7ff))
        else:
            lo=D[i][0];E=D[i][3]
            if E:
                nx='0x%x'%((A+i+2)&0x7ff)
                if lo.k in('ib','ibz'):nx='(ambil ? 0x%x : %s)'%((A+i+1+lo.im)&0x7ff,nx)
                elif lo.k in('b','bal'):nx='0x%x'%((A+i+1+lo.im)&0x7ff)
                else:nx='tuju'
                w('        hasil = VU_SELESAI | %s; goto keluar;'%nx)
            elif lo.k in('b','bal'):w('        '+lompat(i+1+lo.im))
            elif lo.k in('jr','jalr'):w('        pc = tuju; goto ulang;')
            else:
                x,y=sisi_keluar(0),sisi_keluar(1)
                w('        if (ambil) %s'%('{ %s %s }'%(x,lompat(i+1+lo.im)) if x else lompat(i+1+lo.im)))
                if y:w('        '+y)
                w('        '+lompat(i+2))
        kulit(out,awal_isi)
        w('    }')
    w('keluar:\n    s.acc = acc; s.q = q; s.qn = qn; s.i = I; s.p = p; s.pn = pn; s.cyc = cyc; s.qr = qr; s.pr = pr; s.cw = cw;')
    w('    '+' '.join('s.vf[%d] = f%d;'%(r,r) for r in sorted(wf)))
    w('    '+' '.join('s.vi[%d] = i%d;'%(r,r) for r in sorted(wi)))
    w('    return hasil;\n}\n')
    return '\n'.join(out),len(blok)
def sidik(P):
    M=(1<<64)-1;h=0x9E3779B97F4A7C15^len(P)
    for l,u in P:h=((h^(l|u<<32))*0x100000001B3)&M;h^=h>>29
    return h
def entri_mscal(path):
    b=open(path,'rb').read()[0x80:0x80+0x685880];W=struct.unpack('<%dI'%(len(b)//4),b);r=set()
    for w in W:
        if w>>16 in(0x1400,0x1500) and (w&0xffff)<0x800:r.add(w&0xffff)
    return r
def main():
    elf,out=sys.argv[1:3];os.makedirs(out,exist_ok=True);ent=entri_mscal(elf)
    tamb=os.path.join(os.path.dirname(os.path.abspath(__file__)),'vu_masuk.txt')
    if os.path.exists(tamb):ent|={int(x,16) for x in open(tamb).read().split()}
    # alamat balik yang dimuat sebagai konstanta, dan lompatan ke overlay lain
    # Konstanta di dalam program sendiri hanya berlaku untuk program itu; yang menunjuk ke luar berlaku untuk program lain.
    sendiri={}
    for A,P,C in ambil(elf):
        punya=sendiri.setdefault(id(P) if 0 else (A,tuple(P)),set())
        jr={r for l,u in P if not u>>31 for o in[bawah(l)] if o.k in('jr','jalr') for r in o.ri}|{15,8,12}
        for i,(l,u) in enumerate(P):
            if u>>31:continue
            o=bawah(l)
            if o.k=='iaddi' and not o.ri and o.wi in jr and 0<=o.imm<0x800:
                if A<=o.imm<A+len(P):punya.add(o.imm)
                else:ent.add(o.imm)
            if o.k in('b','bal','ib','ibz'):
                t=A+i+1+o.im
                if not A<=t<A+len(P):ent.add(t&0x7ff)
    print('titik masuk luar %d, sendiri rata %.0f'%(len(ent),sum(map(len,sendiri.values()))/len(sendiri)));print('titik masuk:',' '.join('%x'%e for e in sorted(ent)))
    for _ in range(3):                                     # titik tetap lintas program
        for A,P,C in ambil(elf):
            try:program(0,A,P,ent|sendiri[(A,tuple(P))])
            except ValueError:pass
        if PERLU_LUAR==LAPOR:break
        PERLU_LUAR.update(LAPOR)
    print('flag dibaca di titik masuk:',PERLU_LUAR)
    lihat=set();K=[];G=[];src=[];gagal=0;nk=0
    for A,P,C in ambil(elf):
        if P in lihat:continue
        lihat.add(P)
        try:kode,nb=program(len(G),A,P,ent|sendiri[(A,tuple(P))])
        except ValueError as e:print('dilewati @%x n %d: %s'%(A,len(P),e));gagal+=1;continue
        ks=len(K)
        for a,n in C:K.append((a,n,sidik(P[a-A:a-A+n])))
        G.append((A,len(P),ks,len(C)));src.append(kode)
    H='#include "kof_vu.h"\n#include <bit>\n'
    per=6;f=0
    ada=set()
    assert ASLI_ADA==set(ASLI),ASLI_ADA
    def tulis(nm,s):
        ada.add(nm);p=out+'/'+nm
        if not os.path.exists(p) or open(p).read()!=s:open(p,'w').write(s)
    for i in range(0,len(src),per):tulis('vu_%02d.cpp'%(i//per),H+'\n'.join(src[i:i+per]))
    t=H+''.join('uint32_t vu_g%d(KofVu &, uint32_t);\n'%i for i in range(len(G)))
    t+='extern const KofVuKeping g_vuKeping[] = {\n'+''.join('    {0x%x, %d, 0x%016xull},\n'%k for k in K)+'};\n'
    t+='extern const KofVuGambar g_vuGambar[] = {\n'+''.join('    {0x%x, %d, %d, %d, vu_g%d},\n'%(g+(i,)) for i,g in enumerate(G))+'};\nextern const unsigned g_vuJumlah = %d;\n'%len(G)
    tulis('vu_tabel.cpp',t)
    for x in os.listdir(out):
        if x not in ada:os.remove(out+'/'+x)
    print(len(G),'program,',gagal,'dilewati')
main()
