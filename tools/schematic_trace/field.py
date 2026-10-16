# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import sys; sys.path.insert(0,'.')
import sim
s=sim.Sim('c017')
for k,v in {"N.MREQ":1,"N.IORQ":1,"N.RD":1,"N.WR":1,"A14":0,"A15":0}.items(): s.set(k,v,0)
s.settle()
ids={'K':'boxe235','L':'boxe234','M':'boxe213','N':'boxe233','O':'boxe232','P':'boxe231','Q':'boxe230','R':'boxe229','S':'boxe228'}
for nm,cid in ids.items():
    c=[c for c in s.comps if c['id']==cid][0]
    s.watch[[p['net'] for p in c['pins'] if p['role']=='q'][0]]=nm
N=int(sys.argv[1])
for c in range(N):
    s.set('OSC',1,c*80); s.set('OSC',0,c*80+40); s.run_until(c*80+79)
st={k:0 for k in ids}
ev=sorted((t,k,v) for k,tr in s.trace.items() for t,v in tr); i=0; out=[]
for line in range(1,N//896):
    T=line*896*80+100*80
    while i<len(ev) and ev[i][0]<T: st[ev[i][1]]=ev[i][2]; i+=1
    out.append((st['K']+2*st['L']+4*st['M'], sum(st[b]<<k for k,b in enumerate('NOPQRS'))))
print(out[:400:3])
