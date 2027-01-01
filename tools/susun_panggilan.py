#!/usr/bin/env python3
"""Ubah panggilan lewat tabel hasil ps2_recomp menjadi panggilan langsung.
Pakai: susun_panggilan.py GEN_ASAL GEN_HASIL
Berhenti dengan kode 1 bila masih ada panggilan bertarget tetap yang lewat tabel."""
import os,re,sys
src,dst=sys.argv[1:3];os.makedirs(dst,exist_ok=True)
reg=open(src+'/register_functions.cpp').read()
fn={int(a,16):n for n,a in re.findall(r'Table\[\d+\] = (\w+); // 0x([0-9a-f]+)',reg)}
# urutan menurut alamat di berkas; nama pertama = pemilik
CALL=re.compile(r'if \(!runtime->dispatchGuestBranch\(rdram, ctx, 0x([0-9A-F]+)u, 0x[0-9A-F]+u, (0x[0-9A-F]+u), PS2Runtime::GuestBranchKind::DirectCall, "[^"]*"\)\)')
JUMP=re.compile(r'if \(!runtime->dispatchGuestBranch\(rdram, ctx, 0x([0-9A-F]+)u, 0x[0-9A-F]+u, 0x0u, PS2Runtime::GuestBranchKind::DirectJump, "[^"]*"\)\) \{\s*return;\s*\}')
ICALL=re.compile(r'if \(!runtime->dispatchGuestBranch\(rdram, ctx, ([^,]+), (0x[0-9A-F]+u), (0x[0-9A-F]+u), PS2Runtime::GuestBranchKind::IndirectCall, "[^"]*"\)\)')
IJUMP=re.compile(r'if \(!runtime->dispatchGuestBranch\(rdram, ctx, ([^,]+), (0x[0-9A-F]+u), 0x0u, PS2Runtime::GuestBranchKind::IndirectJump, "[^"]*"\)\) \{\s*return;\s*\}')
# pc per instruksi: buang bila isinya satu pernyataan tanpa runtime / pindah alur
PC=re.compile(r'(    // 0x[0-9a-f]+: 0x[^\n]*\n)    ctx->pc = 0x[0-9a-f]+u;\n(?=(    [^\n]*;\n)(?:    //|label_))')
# penanda slot tunda: hanya dipakai bila isinya bisa memanggil runtime
DS=re.compile(r'[ ]+ctx->pc = 0x[0-9A-Fa-f]+u;\n[ ]+ctx->in_delay_slot = true;\n[ ]+ctx->branch_pc = 0x[0-9A-Fa-f]+u;\n((?:(?![ ]+ctx->in_delay_slot)[^\n]*\n){0,40}?)[ ]+ctx->in_delay_slot = false;\n')
# pc sebelum label / komentar instruksi berikutnya, dan pc sebelum goto lokal: tidak ada pembacanya
PL=re.compile(r'\n    ctx->pc = 0x[0-9A-Fa-f]+u;(?=\n(?:    // 0x|label_))')
PG=re.compile(r'\n[ ]+ctx->pc = 0x[0-9A-Fa-f]+u;(?=\n[ ]+goto label_)')
# pc sebelum percabangan lokal atau operasi VU0 satu baris: tidak ada pembacanya bila bloknya tidak memanggil runtime
PB=re.compile(r'    ctx->pc = 0x[0-9A-Fa-f]+u;\n(?=(    \{\n        const bool branch_taken(?:[^\n]*\n)+?    \}\n))')
PV=re.compile(r'    ctx->pc = 0x[0-9A-Fa-f]+u;\n(?=(    \{ __m128[^\n]*\n))')
# jal ke fungsi yang sama (rekursi) ditulis ps2_recomp sebagai goto: saat kembali, tumpukan dibongkar sampai penjadwal. Jadikan panggilan.
REK=re.compile(r'(SET_GPR_U32\(ctx, 31, (0x[0-9A-F]+u)\);\n(?:(?!label_|    goto )[^\n]*\n){0,20}?)    ctx->pc = 0x([0-9A-F]+)u;\n    goto label_[0-9a-f]+;\n    ctx->pc = \2;\n')
# fungsi yang berakhir tanpa jr: alirannya jatuh ke fungsi berikutnya. Dulu lewat penjadwal; jalankan langsung.
JATUH=re.compile(r'\n    ctx->pc = 0x([0-9a-fA-F]+)u;\n\}\s*$')
n=dict(vu0=0,jatuh=0,rekursi=0,ds=0,cabang=0,langsung=0,lompat=0,reg=0,lompat_reg=0,pc=0,hilang=0)
def call(m):
    f=fn.get(int(m[1],16))
    if not f:n['hilang']+=1;return m[0]
    n['langsung']+=1;return f'if (!kofPanggil(rdram, ctx, runtime, {f}, 0x{m[1]}u, {m[2]}))'
def jump(m):
    f=fn.get(int(m[1],16))
    if not f:n['hilang']+=1;return m[0]
    n['lompat']+=1;return f'kofLompat(rdram, ctx, runtime, {f}, 0x{m[1]}u); return;'
def icall(m):n['reg']+=1;return f'if (!kofPanggilReg(rdram, ctx, runtime, {m[1]}, {m[2]}, {m[3]}))'
def ijump(m):n['lompat_reg']+=1;return f'kofLompatReg(rdram, ctx, runtime, {m[1]}, {m[2]}); return;'
def jatuh(m):
    f=fn.get(int(m[1],16))
    if not f:return m[0]
    n['jatuh']+=1;return f'\n    kofLompat(rdram, ctx, runtime, {f}, 0x{m[1]}u);\n}}\n'
def rek(m):
    f=fn.get(int(m[3],16))
    if not f:n['hilang']+=1;return m[0]
    n['rekursi']+=1;return f'{m[1]}    if (!kofPanggil(rdram, ctx, runtime, {f}, 0x{m[3]}u, {m[2]})) {{\n        return;\n    }}\n'
def pc(m):
    s=m[2]
    if 'runtime' in s or 'return' in s or 'goto' in s or 'ctx->pc' in s or 'cop0' in s:return m[0]
    n['pc']+=1;return m[1]
def pb(m):
    if 'runtime->' in m[1] or 'ctx->pc =' in m[1] and 'kofCek' not in m[1] or 'ctx->pc !' in m[1]:return m[0]
    n['cabang']+=1;return ''
def ds(m):
    if 'runtime' in m[1]:return m[0]
    n['ds']+=1;return m[1]
# operasi VU0: kali-tambah sekali periksa, lajur dan siaran tanpa topeng yang dihitung saat jalan
SIAR=re.compile(r'_mm_shuffle_ps\((ctx->vu0_vf\[\d+\]), \1, _MM_SHUFFLE\((\d),\2,\2,\2\)\)')
TOPENG=re.compile(r'__m128i mask = _mm_set_epi32\(([-0-9, ]+)\); (ctx->vu0_\w+(?:\[\d+\])?) = (?:_mm_blendv_ps|PS2_VBLEND)\(\2, res, _mm_castsi128_ps\(mask\)\);')
TOPENG2=re.compile(r'(ctx->vu0_\w+(?:\[\d+\])?) = _mm_blendv_ps\(\1, res, _mm_castsi128_ps\(_mm_set_epi32\(([-0-9, ]+)\)\)\);')
KT=re.compile(r'__m128 mul_res = PS2_VMUL\((.+?)\); __m128 res = PS2_V(ADD|SUB)\(ctx->vu0_acc, mul_res\);')
def lajur(t,m):
    b=[int(x) for x in m.split(',')];assert all(x in(0,-1) for x in b) and len(b)==4,m
    return '%s = kofLajur<%d>(%s, res);'%(t,sum(1<<k for k in range(4) if b[3-k]),t)
def vu0(m):
    s=m[0];n['vu0']+=1
    s=SIAR.sub(r'kofSiar<\2>(\1)',s)
    s=KT.sub(lambda k:'__m128 res = ps2_vm%s(ctx->vu0_acc, %s);'%(k[2].lower(),k[1]),s)
    s=TOPENG.sub(lambda k:lajur(k[2],k[1]),s);return TOPENG2.sub(lambda k:lajur(k[1],k[2]),s)
VU0=re.compile(r'(?m)^ *\{ __m128[^\n]*(?:PS2_V|_mm_)[^\n]*\}$')
# kait: fungsi C++ yang dijalankan tepat di awal fungsi game (bukan saat dilanjutkan penjadwal)
KAIT={'sub_0013B2F0_0x13b2f0':('kof_cheat.h','kofKaitKamera'),'sub_00380600_0x380600':('kof_cheat.h','kofKaitPerintah')}
baru=set()
for f in sorted(os.listdir(src)):
    s=open(f'{src}/{f}').read()
    if f.endswith('.cpp') and f!='register_functions.cpp':
        s=JATUH.sub(jatuh,s);s=REK.sub(rek,s);s=CALL.sub(call,s);s=JUMP.sub(jump,s);s=ICALL.sub(icall,s);s=IJUMP.sub(ijump,s);
        if 'if (ctx->pc == 0x' not in s:s=DS.sub(ds,s);s=PC.sub(pc,s);s=PG.sub('',s);s=PL.sub('',s);s=PB.sub(pb,s);s=PV.sub(pb,s)
        s=s.replace('runtime->eeCheckpointDue()','kofCek(runtime, 32)')
        s=VU0.sub(vu0,s)
        # memori game tidak pernah tumpang tindih dengan register: biarkan compiler menahan register
        s=re.sub(r'(?m)^(void \w+\(uint8_t\s*\*\s*rdram, R5900Context\s*\*)\s*ctx,',r'\1 __restrict ctx,',s)
        s=s.replace('#include "ps2_stubs.h"\n','#include "ps2_stubs.h"\n#include "kof_panggil.h"\n',1)
        if 'kof' in s and 'kof_panggil.h' not in s:s='#include "kof_panggil.h"\n'+s
    if f=='sub_0014B3C8_0x14b3c8.cpp':
        # menunggu GS selesai (hanya interupsi yang bisa mengubah syaratnya): lompati waktu, jangan berputar per 32 siklus
        s,c=re.subn(r'(ctx->pc = 0x14B4A0u;\n\s*if \()kofCek\(runtime, 32\)',r'\1runtime->eeTungguPeristiwa()',s);assert c==1,c
    if f[:-4] in KAIT:
        h,k=KAIT[f[:-4]];s,c=re.subn(r'(        default: break;\n    \}\n)',rf'\1    {k}(rdram, ctx, runtime);\n',s,count=1)
        assert c==1,f;s=f'#include "{h}"\n'+s
    if f=='register_functions.cpp':
        # 98 ribu penugasan dalam satu fungsi membuat GCC aarch64 bekerja 37 menit: jadikan data + satu putaran
        isi=re.findall(r'Table\[(\d+)\] = (\w+);',s);i=s.index('namespace {')
        s=(s[:i]+'namespace {\nstruct Isi { uint32_t slot; PS2Runtime::RecompiledFunction fn; };\nconst Isi kIsi[] = {\n'
           +''.join('{%s,%s},\n'%x for x in isi)+'};\nstruct Pasang { Pasang() { for (const Isi &x : kIsi) g_ps2RecompiledFunctionTable[x.slot] = x.fn; } };\n'
           'const Pasang kPasang;\n}\n')
    baru.add(f);p=f'{dst}/{f}'
    if not os.path.exists(p) or open(p).read()!=s:open(p,'w').write(s)   # waktu berkas dijaga untuk cache
for f in set(os.listdir(dst))-baru:os.remove(f'{dst}/{f}')
print(n)
sisa=sum(open(f'{dst}/{f}').read().count('GuestBranchKind::Direct') for f in baru)
print('sisa lewat tabel:',sisa);sys.exit(1 if sisa else 0)
