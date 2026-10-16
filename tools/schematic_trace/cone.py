# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The logic cone behind a net, a few levels deep: each driver with its inputs' drivers."""
import sys; sys.path.insert(0, '.')
import sim
s = sim.Sim(sys.argv[1]); start = sys.argv[2]; depth = int(sys.argv[3])
names = {v: k for k, v in s.ids.items()}
cell_name = {}
import json
row = sorted([c for c in s.comps if c['type'].startswith('box') and c['box'][1] < 700], key=lambda c: c['box'][0])
for nm, c in zip("A B C D E F G H I J K L M N O P Q R S T U V W X".split(), row):
    cell_name[c['id']] = nm
def label(n):
    if n in names: return names[n]
    d = s.drivers[n]
    if not d: return f"n{n}?"
    c = s.comps[d[0]]; role = [p['role'] for p in c['pins'] if p['net'] == n and p['role'] in ('out', 'q', 'nq')][0]
    if c['id'] in cell_name: return f"{cell_name[c['id']]}.{role}"
    return f"{c['id']}"
def show(n, d, ind):
    d0 = s.drivers[n]
    if not d0 or d == 0 or (n in names and ind > 0):
        return
    c = s.comps[d0[0]]
    if c['id'] in cell_name: return
    ins = [p['net'] for p in c['pins'] if p['role'] not in ('out', 'q', 'nq')]
    print("  " * ind + f"{label(n)} = {c['type']}(" + ", ".join(label(i) for i in ins) + ")")
    for i in ins:
        show(i, d - 1, ind + 1)
n = s.ids[start] if start in s.ids else int(start)
show(n, depth, 0)
