#!/usr/bin/env python3
"""Membuat arsip shader untuk jalur deko3d (gsdk).
   buat_shader_dk.py uam <program uam> <hasil.bin>          dipakai workflow: DKSH untuk GPU Switch
   buat_shader_dk.py spv <program glslang> <hasil.bin>      dipakai simulasi PC (gsdk/uji)
   buat_shader_dk.py kumpul <pipa.bin> ...                  tambahkan kombinasi yang terekam ke gsdk/kombinasi.txt
Arsip: 'KDK1', jumlah, lalu {kunci, awal, besar}; isi dirata 256. Kunci harus sama dengan kunciFs() di gsdk.cpp."""
import os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'gsdk')
N = ['TME', 'TFX', 'TCC', 'FGE', 'ATE', 'KALI', 'LILIT_U', 'LILIT_V', 'SPR', 'DARI_RT', 'F_FIX', 'FBA', 'DATE']
BIT = [1, 2, 1, 1, 2, 3, 3, 3, 1, 2, 1, 1, 2]
VS, SERBA = 0x80000000, 0x7FFFFFFF

def baku(k):                                            # buang perbedaan yang tidak mengubah hasil
    tme, tfx, tcc, fge, ate, kali, lu, lv, spr, rt, ff, fba, date = k
    if not tme: tfx = tcc = lu = lv = spr = rt = 0
    if not tcc: rt = 0; tfx = 2 if tfx == 3 else tfx
    if kali in (0, 4): ff = 0
    return tme, tfx, tcc, fge, ate, kali, lu, lv, spr, rt, ff, fba, date

def kunci(k):
    v = s = 0
    for a, b in zip(k, BIT): v |= a << s; s += b
    return v

def semua():
    lihat = {baku(tuple(map(int, l.split()))) for l in open(f'{D}/kombinasi.txt') if l.strip() and l[0] != '#'}
    # Bagian tekstur yang pernah terlihat x semua bagian piksel: keadaan blending/uji baru pada tekstur lama tetap punya shader cepat.
    piksel = [(fge, ate, kali, ff, fba, date) for fge in (0, 1) for ate in (0, 1, 2) for kali in range(5) for ff in (0, 1) for fba in (0, 1) for date in (0, 1, 2)]
    tek = {(k[0], k[1], k[2], k[6], k[7], k[8], k[9]) for k in lihat} | {(0,) * 7}
    # Bentuk yang lazim walau belum terekam: modulate, sampler atau ulang/klem sendiri, sprite atau segitiga, tekstur atau hasil gambar.
    tek |= {(1, 0, tcc, u, v, spr, rt) for tcc in (0, 1) for u in (0, 3, 4) for v in (0, 3, 4) for spr in (0, 1) for rt in ((0, 1) if tcc else (0,))}
    jarang = {(k[3], k[4], k[5], k[10], k[11], k[12]) for k in lihat}
    h = set(lihat)
    for t in tek:
        for q in piksel:
            # FBA dan DATE jarang: hanya bila pernah terlihat bersama keadaan itu, atau tanpa keduanya
            if (q[4] or q[5]) and q not in jarang: continue
            h.add(baku((t[0], t[1], t[2], q[0], q[1], q[2], t[3], t[4], t[5], t[6], q[3], q[4], q[5])))
    return sorted(h)

def main():
    a = sys.argv
    if a[1] == 'kumpul':
        p = f'{D}/kombinasi.txt'; s = set()
        if os.path.exists(p): s = {tuple(map(int, l.split())) for l in open(p) if l.strip() and l[0] != '#'}
        for f in a[2:]:
            b = open(f, 'rb').read(); assert b[:4] == struct.pack('<I', 0x47535631), f
            for i in range(4, len(b) - 24, 25): s.add(baku(tuple(b[i:i + 13])))
        with open(p, 'w') as o: o.write('# ' + ' '.join(N) + '\n' + ''.join(' '.join(map(str, k)) + '\n' for k in sorted(s)))
        print(len(s), 'kombinasi'); return
    mode, alat, hasil = a[1:4]; tmp = tempfile.mkdtemp()
    vs, fs = (open(f'{D}/shader/gsdk.{x}').read() for x in ('vert', 'frag'))
    kerja = [(VS | i, 'vert', f'#define SPR {i}\n', vs) for i in (0, 1)] + [(SERBA, 'frag', '#define SERBA\n', fs)]
    kerja += [(kunci(k), 'frag', ''.join(f'#define {n} {v}\n' for n, v in zip(N, k)), fs) for k in semua()]
    def satu(x):
        key, j, d, isi = x; f = f'{tmp}/{key:08x}.{j}'; o = f + '.o'
        if mode == 'spv': isi = isi.replace('(binding = ', '(set = 1, binding = ')
        open(f, 'w').write('#version 460\n' + d + isi)
        c = [alat, '-s', j, '-o', o, f] if mode == 'uam' else [alat, '-V', '--target-env', 'vulkan1.0', f, '-o', o]
        r = subprocess.run(c, capture_output=True, text=True)
        if r.returncode or not os.path.exists(o): sys.exit(f'{f}: {r.stdout}{r.stderr}')
        b = open(o, 'rb').read()
        if mode == 'spv': b = struct.pack('<4sII', b'SPVK', j == 'frag', len(b)) + b
        return key, b
    with ThreadPoolExecutor(os.cpu_count()) as e: r = sorted(e.map(satu, kerja))
    pos = (8 + 12 * len(r) + 255) & ~255; kep = struct.pack('<4sI', b'KDK1', len(r)); badan = b''
    bagian = []
    for k, b in r:
        kep += struct.pack('<III', k, pos, len(b)); b += bytes(-len(b) % 256); bagian.append(b); pos += len(b)
    with open(hasil, 'wb') as o: o.write(kep + bytes(-len(kep) % 256) + b''.join(bagian))
    print(len(r), 'shader,', pos // 1024, 'KB')
main()
