# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""For each free end of an undriven net (undriven.py's listing), the nearest wire straight ahead
across a gap of up to 150 px (any segment of another net, offset within 10): candidate joins.
Prints 'k net x y -> net2 x2 y2 gap', and a contact sheet spanning each gap."""
import json, sys
sys.path.insert(0, '.')
import fitz
from PIL import Image, ImageDraw
cache, pdf, listing, out = sys.argv[1:5]
nl = json.load(open(cache + '/netlist.json'))
segs = [(int(n), s) for n, v in nl['nets'].items() for s in v]
doc = fitz.open(pdf)[0]
cells = []
for line in open(listing):
    k, n, x, y = map(int, line.split())
    own = [s for m, s in segs if m == n]
    # the direction the wire leaves this end: away from the segment's far end
    best = None
    for s in own:
        for (ex, ey), (ox, oy) in (((s[0], s[1]), (s[2], s[3])), ((s[2], s[3]), (s[0], s[1]))):
            if abs(ex - x) <= 2 and abs(ey - y) <= 2:
                dx, dy = ex - ox, ey - oy
                L = max(abs(dx), abs(dy)) or 1
                ux, uy = round(dx / L), round(dy / L)
                for t in range(4, 151, 2):
                    px, py = x + ux * t, y + uy * t
                    for m, q in segs:
                        if m == n:
                            continue
                        if min(q[0], q[2]) - 10 <= px <= max(q[0], q[2]) + 10 and min(q[1], q[3]) - 10 <= py <= max(q[1], q[3]) + 10:
                            # same direction lines only (a continuation), its nearest point
                            if (q[0] == q[2]) == (ux == 0):
                                best = (t, m, round(px), round(py)); break
                    if best: break
    if best:
        t, m, px, py = best
        print(k, n, x, y, '->', m, px, py, t)
        x0, x1, y0, y1 = min(x, px) - 50, max(x, px) + 50, min(y, py) - 50, max(y, py) + 50
        pix = doc.get_pixmap(matrix=fitz.Matrix(1.5, 1.5), clip=fitz.Rect(x0 / 2, y0 / 2, x1 / 2, y1 / 2))
        im = Image.frombytes("RGB", (pix.width, pix.height), pix.samples)
        d = ImageDraw.Draw(im); sc = 0.75
        d.line([((x - x0) * sc, (y - y0) * sc), ((px - x0) * sc, (py - y0) * sc)], fill=(255, 0, 0), width=2)
        d.text((2, 2), str(k), fill=(255, 0, 0))
        cells.append(im)
    else:
        print(k, n, x, y, '-> nothing')
if cells:
    W = sum(c.width for c in cells) + 5 * len(cells); H = max(c.height for c in cells)
    sheet = Image.new("RGB", (W, H), "white"); xx = 0
    for c in cells:
        sheet.paste(c, (xx, 0)); xx += c.width + 5
    sheet.save(out)
