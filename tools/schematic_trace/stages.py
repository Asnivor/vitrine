# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import sys; sys.path.insert(0,'.')
import sim
s=sim.Sim(sys.argv[1]); N=int(sys.argv[2])
for k,v in {"N.MREQ":1,"N.IORQ":1,"N.RD":1,"N.WR":1,"A14":0,"A15":0}.items(): s.set(k,v,0)
s.settle()
row=sorted([c for c in s.comps if c['type'].startswith('box') and c['box'][1]<700],key=lambda c:c['box'][0])
names="A B C D E F G H I J K L M N O P Q R S T U V W X".split()
qs={}
for nm,c in zip(names,row):
    q=[p['net'] for p in c['pins'] if p['role']=='q'] or [p['net'] for p in c['pins'] if p['role']=='nq']
    if q: s.watch[q[0]]=nm; qs[nm]=c['id']
for c in range(N):
    s.set('OSC',1,c*80); s.set('OSC',0,c*80+40); s.run_until(c*80+79)
for nm in names:
    tr=s.trace.get(nm,[])
    r=[t for t,v in tr if v==1]
    per=sorted({round((b-a)/320) for a,b in zip(r,r[1:])})
    print(nm, qs.get(nm), len(tr), 'rise periods (T):', per[:8])
