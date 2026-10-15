# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Draws undriven nets (red) and driving pins (green) over a crop, for finding tracing faults."""
import json, sys
from PIL import Image, ImageDraw
sys.path.insert(0, '.')
import sim
Image.MAX_IMAGE_PIXELS = None
cache, out = sys.argv[1], sys.argv[2]
x0, y0, x1, y1 = map(int, sys.argv[3].split(','))
s = sim.Sim(cache)
nl = json.load(open(cache + '/netlist.json'))
im = Image.open(cache + '/ink.png').convert('RGB').crop((x0, y0, x1, y1))
dr = ImageDraw.Draw(im)
und = {n for n in s.readers if not s.drivers[n] and n not in s.names}
for n, segs in nl['nets'].items():
    col = (230, 0, 0) if int(n) in und else None
    if col:
        for a, b, c, d in segs:
            dr.line([(a - x0, b - y0), (c - x0, d - y0)], fill=col, width=5)
for c in nl['comps']:
    for p in c['pins']:
        if p['role'] in ('out', 'q', 'nq'):
            dr.ellipse([p['x'] - x0 - 8, p['y'] - y0 - 8, p['x'] - x0 + 8, p['y'] - y0 + 8], outline=(0, 170, 0), width=4)
im.save(out, quality=88)
