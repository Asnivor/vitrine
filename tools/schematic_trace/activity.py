# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import sys; sys.path.insert(0,'.')
import sim
s=sim.Sim(sys.argv[1]); n_osc=int(sys.argv[2])
for k,v in {"N.MREQ":1,"N.IORQ":1,"N.RD":1,"N.WR":1,"A14":0,"A15":0}.items(): s.set(k,v,0)
s.settle()
for n in range(len(s.drivers)+5000): s.watch[n]=n
for c in range(n_osc):
    s.set('OSC',1,c*80); s.set('OSC',0,c*80+40); s.run_until(c*80+79)
edges={k:len(v) for k,v in s.trace.items()}
row=sorted([c for c in s.comps if c['type'].startswith('box') and c['box'][1]<700],key=lambda c:c['box'][0])
for c in row:
    print(c['id'],c['type'],c['box'][0],' '.join(f"{p['role']}:{p['net']}({edges.get(p['net'],0)})" for p in sorted(c['pins'],key=lambda p:p['role'])))
for nm in ("N.CPU","N.INT","N.RAS","N.CAS","A0","N.ROMCS"):
    print(nm, edges.get(s.ids.get(nm),0))
