# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Describe components by id or by a point: each pin's net, that net's name, and its driver."""
import json, sys
nl = json.load(open(sys.argv[1] + '/netlist.json'))
names = {int(k): v for k, v in nl['names'].items()}
drv = {}
for c in nl['comps']:
    for p in c['pins']:
        if p['role'] in ('out', 'q', 'nq'):
            drv.setdefault(p['net'], []).append(f"{c['id']}.{p['role']}")
def find(arg):
    if ',' in arg:
        x, y = map(float, arg.split(','))
        return [c for c in nl['comps'] if c['box'][0] - 5 <= x <= c['box'][2] + 5 and c['box'][1] - 5 <= y <= c['box'][3] + 5]
    return [c for c in nl['comps'] if c['id'] == arg]
for a in sys.argv[2:]:
    for c in find(a):
        print(f"{c['id']} {c['type']}/{c['dir']} at {c['box'][:2]}")
        for p in sorted(c['pins'], key=lambda p: p['role']):
            n = p['net']
            print(f"   {p['role']:4} net {n:5} {names.get(n, ''):10} driven by {drv.get(n, ['-'])}  @{p['x']},{p['y']}")
