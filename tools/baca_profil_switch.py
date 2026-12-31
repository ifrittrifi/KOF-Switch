#!/usr/bin/env python3
"""Baca KOF-Switch.profil dari Switch: baca_profil_switch.py KOF-Switch.profil KOF-Switch.map.gz [vsync_awal vsync_akhir] [banyak]"""
import bisect, collections, gzip, struct, sys
b = open(sys.argv[1], 'rb').read()
if b[:16].endswith(b'48ef36c'): b = b[:31] + b' ' + b[31:]   # build 48ef36c menulis kepala 31 byte
print(b[:32].decode('latin1').strip())
nama, alamat, dasar = [], [], None
for l in gzip.open(sys.argv[2], 'rt', errors='replace'):
    p = l.rstrip('\n').split(' ', 2)
    if len(p) < 3 or p[1] not in 'tTwW': continue
    a = int(p[0], 16); alamat.append(a); nama.append(p[2])
    if p[2] == '__libnx_exception_handler': dasar = a
assert dasar is not None, 'peta tidak cocok'
awal, akhir = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (0, 1 << 40)
banyak = int(sys.argv[5]) if len(sys.argv) > 5 else 30
def cari(d):
    i = bisect.bisect_right(alamat, dasar + d) - 1; return nama[i][:90] if i >= 0 else '?'
utas, pc, lr, vs, tanda = {}, collections.defaultdict(collections.Counter), collections.defaultdict(collections.Counter), 0, []
for j, a, c in struct.iter_unpack('<Iii', b[32:len(b) - (len(b) - 32) % 12]):
    if j == 101: utas[a] = struct.pack('<i', c).rstrip(b'\0').decode('latin1')
    elif j == 100: vs = a; tanda.append((a, c))
    elif j < 8 and awal <= vs <= akhir: f = cari(a); pc[j][f] += 1; lr[j][f + '  <- ' + cari(c)] += 1
laju = [(v1 - v0) * 1000 / (m1 - m0) for (v0, m0), (v1, m1) in zip(tanda, tanda[1:]) if m1 > m0 and awal <= v0 <= akhir]
if laju: print('vsync game per detik (60 = penuh): rata %.1f terendah %.1f; rentang vsync %d..%d' % (sum(laju) / len(laju), min(laju), tanda[0][0], tanda[-1][0]))
for j in sorted(pc):
    n = sum(pc[j].values()); print('\n== %s (%d cuplikan)' % (utas.get(j, j), n))
    for f, k in lr[j].most_common(banyak): print('%5.1f%%  %s' % (100 * k / n, f))
