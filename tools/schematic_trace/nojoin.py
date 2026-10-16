# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Add junctions (by index in a junctions.py listing) to manual.json's no_join.
  python -I nojoin.py <cache> <listing.txt> i,j,k"""
import json, sys
cache, listing, idx = sys.argv[1], sys.argv[2], {int(v) for v in sys.argv[3].split(',')}
pts = {}
for line in open(listing):
    p = line.split()
    if len(p) == 3 and p[0].isdigit():
        pts[int(p[0])] = [int(p[1]), int(p[2])]
m = json.load(open(cache + '/manual.json'))
for i in sorted(idx):
    m.setdefault('no_join', []).append(pts[i])
    print('no_join', pts[i])
json.dump(m, open(cache + '/manual.json', 'w'), indent=1)
