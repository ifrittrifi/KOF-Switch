#!/usr/bin/env python3
"""baca_profil.py BINER PROFIL [N] : persen waktu CPU per thread dan fungsi. Baris profil: "<thread> <heks>|@lib:simbol"."""
import subprocess,sys,bisect,collections
o=subprocess.run(['nm','-C','-n','--defined-only',sys.argv[1]],capture_output=True,text=True).stdout
S=[(int(l.split()[0],16),l.split(None,2)[2]) for l in o.splitlines() if l.split()[1] in'tTwWiuV']
base=[int(l.split()[0],16) for l in o.splitlines() if l.endswith(' __executable_start')]
base=base[0] if base else 0
A=[a for a,_ in S];c=collections.defaultdict(collections.Counter)
for l in open(sys.argv[2]):
    t,v=l.split(None,1);v=v.strip()
    c[t][v if v[0]=='@' else S[max(0,bisect.bisect_right(A,int(v,16)+base)-1)][1].split('(')[0]]+=1
for t,k in sorted(c.items(),key=lambda x:-sum(x[1].values())):
    n=sum(k.values());print('==',t,n,'contoh')
    for f,v in k.most_common(int(sys.argv[3]) if len(sys.argv)>3 else 30):print('%5.1f%% %s'%(100*v/n,f))
