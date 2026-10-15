# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Shortest path between two points' segments, listing each join: to find false connections."""
import sys, json
from collections import deque
sys.path.insert(0, '.')
import tracer, netlist
cache = sys.argv[1]
g = tracer.Graph(cache)
gates = json.load(open(cache + '/gates.json'))
keep, chain = [], []
for (k, s), c in zip(g.segs, g.chain):
    if any(netlist.inside(gt['box'], s[0], s[1], 5) and netlist.inside(gt['box'], s[2], s[3], 5) for gt in gates):
        continue
    keep.append((k, s)); chain.append(c)
g.segs, g.chain = keep, chain
g.compute_real_ends(); g._adj = None
adj = g.adj()
a = g.nearest(*map(int, sys.argv[2].split(','))); b = g.nearest(*map(int, sys.argv[3].split(',')))
prev = {a: None}; q = deque([a])
while q:
    i = q.popleft()
    if i == b: break
    for j in adj[i]:
        if j not in prev:
            prev[j] = i; q.append(j)
path = []
i = b
while i is not None:
    path.append(i); i = prev.get(i)
for i in reversed(path):
    k, s = g.segs[i]
    print(i, k, [round(v) for v in s], g.chain[i])
