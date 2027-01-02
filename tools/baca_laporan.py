#!/usr/bin/env python3
"""Baca hasil alat ukur: baca_laporan.py KOF-Switch-laporan-1.zip [-2.zip ...] [--gambar FOLDER] [--dari VSYNC] [--sampai VSYNC] [--fungsi N]
Mencetak ringkasan, bagian yang berat, dan fungsi terberat tiap thread; --gambar mengeluarkan semua gambar video dan potret sebagai <vsync>.jpg.
Zip dari satu permainan boleh diberikan semuanya; urutannya bebas."""
import argparse, bisect, collections, csv, gzip, io, os, re, struct, zipfile
a = argparse.ArgumentParser(); a.add_argument('zip', nargs='+'); a.add_argument('--gambar'); a.add_argument('--dari', type=int, default=0)
a.add_argument('--sampai', type=int, default=1 << 62); a.add_argument('--fungsi', type=int, default=25); a = a.parse_args()
isi = {}
for z in sorted(a.zip, key=lambda n: (len(n), n)):
    with zipfile.ZipFile(z) as f: isi.update((n, f.read(n)) for n in f.namelist())
urut = lambda awal: [isi[n] for n in sorted(isi) if n.startswith(awal)]
if 'laporan.txt' in isi: print(isi['laporan.txt'].decode('utf8', 'replace').split('\n\n')[0], '\n')

baris = [{k: int(v, 16) if k == 'tombol' else float(v) for k, v in r.items()} for b in urut('perf_') for r in csv.DictReader(io.StringIO(b.decode()))]
baris = [r for r in baris if a.dari <= r['vsync'] <= a.sampai]
if baris:
    kol = [k for k in baris[0] if k not in ('vsync', 'tombol', 'tiga')]
    rata = lambda s, k: sum(r[k] for r in s) / len(s)
    for apa, s in (('adegan 3D', [r for r in baris if r['tiga']]), ('layar 2D', [r for r in baris if not r['tiga']])):
        if not s: continue
        t = sorted(r['selang_ms'] for r in s)
        print(f'{apa}: {len(s)} frame, {1000 / rata(s, "selang_ms"):.1f} fps, tepat waktu {100 * sum(x < 20 for x in t) / len(t):.1f}%, selang 99% {t[int(len(t) * .99)]:.1f} ms, terburuk {t[-1]:.1f} ms')
        print('   rata: ' + '  '.join(f'{k} {rata(s, k):.2f}' for k in kol))
    blok = [baris[i:i + 60] for i in range(0, len(baris), 60)]
    print('\nDetik terberat:')
    for s in sorted(blok, key=lambda s: -rata(s, 'selang_ms'))[:12]:
        print(f'  vsync {s[0]["vsync"]:.0f}-{s[-1]["vsync"]:.0f} {"3D" if s[0]["tiga"] else "2D"}  ' + '  '.join(f'{k} {rata(s, k):.1f}' for k in kol))
    print('\nFrame tersentak:')
    for r in sorted(baris, key=lambda r: -r['selang_ms'])[:12]: print(f'  vsync {r["vsync"]:.0f}  ' + '  '.join(f'{k} {r[k]:.1f}' for k in kol if r[k]))

if 'peta.gz' in isi and urut('profil_'):
    alamat, nama, dasar = [], [], None
    for l in gzip.decompress(isi['peta.gz']).decode('utf8', 'replace').split('\n'):
        p = l.split(' ', 2)
        if len(p) < 3 or p[1] not in 'tTwW': continue
        alamat.append(int(p[0], 16)); nama.append(p[2])
        if p[2] == '__libnx_exception_handler': dasar = alamat[-1]
    def cari(d):
        i = bisect.bisect_right(alamat, dasar + d) - 1; return nama[i].replace('(anonymous namespace)::', '')[:100] if i >= 0 else '?'
    utas, pc, v = {}, collections.defaultdict(collections.Counter), 0
    for j, x, y in struct.iter_unpack('<Iii', b''.join(b[:len(b) // 12 * 12] for b in urut('profil_'))):
        if j == 101: utas[x] = struct.pack('<i', y).rstrip(b'\0').decode('latin1')
        elif j == 100: v = x
        elif j < 8 and a.dari <= v <= a.sampai: pc[j][(x, y)] += 1
    for j in sorted(pc):
        f = collections.Counter(); n = sum(pc[j].values())
        for (x, y), k in pc[j].items(): g = cari(x); f[g + ('  <- ' + cari(y) if re.match(r'mem|svc|str', g) else '')] += k
        print(f'\n== {utas.get(j, j)} ({n} cuplikan)')
        for g, k in f.most_common(a.fungsi): print(f'{100 * k / n:5.1f}%  {g}')

if a.gambar:
    os.makedirs(a.gambar, exist_ok=True); n = 0
    for m in sorted(isi):
        if not m.startswith(('video_', 'potret_')): continue
        for g in re.finditer(rb'\xff\xd8\xff.*?\xff\xfe..vsync=(\d+).*?\xff\xd9', isi[m], re.S):
            open(f'{a.gambar}/{int(g[1]):06d}{"_besar" if m[0] == "p" else ""}.jpg', 'wb').write(g[0]); n += 1
    print(f'\n{n} gambar di {a.gambar}')
