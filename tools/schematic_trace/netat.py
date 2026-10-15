# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import json, sys
nl = json.load(open(sys.argv[1] + '/netlist.json'))
for p in sys.argv[2:]:
    x, y = map(float, p.split(','))
    best = None
    for n, segs in nl['nets'].items():
        for a, b, c, d in segs:
            if min(a, c) - 6 <= x <= max(a, c) + 6 and min(b, d) - 6 <= y <= max(b, d) + 6:
                best = n
    segs = nl['nets'].get(best, [])
    xs = [s[0] for s in segs] + [s[2] for s in segs]; ys = [s[1] for s in segs] + [s[3] for s in segs]
    pins = [(c['id'], q['role'], q['x'], q['y']) for c in nl['comps'] for q in c['pins'] if str(q['net']) == best]
    print(p, 'net', best, 'bbox', (min(xs), min(ys), max(xs), max(ys)) if xs else None, 'pins', pins)
