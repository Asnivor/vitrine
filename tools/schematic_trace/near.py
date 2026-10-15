# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import sys; sys.path.insert(0,'.')
import tracer, json
g=tracer.Graph(sys.argv[1]); x,y=int(sys.argv[2]),int(sys.argv[3]); r=int(sys.argv[4]) if len(sys.argv)>4 else 40
near=[i for i,(k,s) in enumerate(g.segs) if min(s[0],s[2])-r<x<max(s[0],s[2])+r and min(s[1],s[3])-r<y<max(s[1],s[3])+r]
adj=g.adj()
for i in near: print(i,g.segs[i][0],[round(v) for v in g.segs[i][1]],'adj',sorted(adj[i]))
print('dots',[d for d in g.dots if abs(d[0]-x)<r and abs(d[1]-y)<r])
for gt in json.load(open(sys.argv[1]+'/gates.json')):
    a,b,c,d=gt['box']
    if a-r<x<c+r and b-r<y<d+r: print('gate',gt)
