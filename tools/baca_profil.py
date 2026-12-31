#!/usr/bin/env python3
"""baca_profil.py BINER PROFIL [N] : persen waktu CPU per fungsi"""
import subprocess,sys,bisect,collections
o=subprocess.run(['nm','-C','-n','--defined-only',sys.argv[1]],capture_output=True,text=True).stdout
S=[(int(l.split()[0],16),l.split(None,2)[2]) for l in o.splitlines() if l.split()[1] in'tTwWiuV']
base=[int(l.split()[0],16) for l in o.splitlines() if l.endswith(' __executable_start')]
base=base[0] if base else 0
A=[a for a,_ in S];c=collections.Counter();n=0
for l in open(sys.argv[2]):
    v=int(l,16)+base;n+=1
    if v>S[-1][0]+(1<<20):c['(luar: libc/kernel)']+=1;continue
    c[S[bisect.bisect_right(A,v)-1][1].split('(')[0]]+=1
for k,v in c.most_common(int(sys.argv[3]) if len(sys.argv)>3 else 30):print('%5.1f%% %s'%(100*v/n,k))
print(n,'contoh')
