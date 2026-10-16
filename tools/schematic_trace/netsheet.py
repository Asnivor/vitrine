# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A crop around each listed net (from the scan, the net drawn over it in red, its pins circled
green for drivers and blue for readers), to see where a broken net should continue."""
import json, sys
import fitz
from PIL import Image, ImageDraw
cache, pdf, out = sys.argv[1], sys.argv[2], sys.argv[3]
nets = [int(v) for v in sys.argv[4].split(',')]
nl = json.load(open(cache + '/netlist.json'))
doc = fitz.open(pdf)[0]
for n in nets:
    segs = nl['nets'][str(n)]
    xs = [q[0] for q in segs] + [q[2] for q in segs]; ys = [q[1] for q in segs] + [q[3] for q in segs]
    x0, y0, x1, y1 = min(xs) - 150, min(ys) - 150, max(xs) + 150, max(ys) + 150
    sc = min(1.0, 1800 / max(x1 - x0, y1 - y0))
    pix = doc.get_pixmap(matrix=fitz.Matrix(2 * sc, 2 * sc), clip=fitz.Rect(x0 / 2, y0 / 2, x1 / 2, y1 / 2))
    im = Image.frombytes("RGB", (pix.width, pix.height), pix.samples)
    d = ImageDraw.Draw(im)
    for a, b, c, e in segs:
        d.line([((a - x0) * sc, (b - y0) * sc), ((c - x0) * sc, (e - y0) * sc)], fill=(255, 0, 0), width=3)
    for comp in nl['comps']:
        for p in comp['pins']:
            if p['net'] == n:
                col = (0, 170, 0) if p['role'] in ('out', 'q', 'nq') else (0, 0, 255)
                cx, cy = (p['x'] - x0) * sc, (p['y'] - y0) * sc
                d.ellipse([cx - 9, cy - 9, cx + 9, cy + 9], outline=col, width=3)
    d.text((4, 4), f"net {n}  origin {x0},{y0} scale {sc:.3f}", fill=(255, 0, 0))
    im.save(f"{out}_{n}.png")
    print(n, x0, y0, round(sc, 3))
