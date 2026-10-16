# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Shortest path between the wires at two points, listing each join: to find false connections.
Uses the netlist's own graph (netlist.prepare)."""
import sys
from collections import deque
sys.path.insert(0, '.')
import netlist
cache = sys.argv[1]
g, gates, manual = netlist.prepare(cache)
adj = g.adj()
a = g.nearest(*map(int, sys.argv[2].split(','))); b = g.nearest(*map(int, sys.argv[3].split(',')))
prev = {a: None}; q = deque([a])
while q:
    i = q.popleft()
    if i == b: break
    for j in adj[i]:
        if j not in prev:
            prev[j] = i; q.append(j)
if b not in prev:
    print("not connected"); sys.exit()
path = []
i = b
while i is not None:
    path.append(i); i = prev.get(i)
for i in reversed(path):
    k, s = g.segs[i]
    print(i, k, [round(v) for v in s], g.chain[i])
