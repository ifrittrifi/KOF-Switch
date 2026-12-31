#!/usr/bin/env python3
"""tambah_entri.py KONFIG.toml DAFTAR : masukkan alamat dari periksa_petunjuk.py ke entry_points."""
import sys,re
s=open(sys.argv[1]).read();n=0;t=''
for l in open(sys.argv[2]):
    a=l.split()[0]
    if a.lower() in s.lower():continue
    t+=f'  "fn_{a[2:]}@{a}",\n';n+=1
s=s.replace('entry_points = [\n','entry_points = [\n'+t,1);open(sys.argv[1],'w').write(s);print('ditambah',n)
