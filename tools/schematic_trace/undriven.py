# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Contact sheets of the undriven nets: for each, every free wire end that isn't a pin, cropped from the
scan (90 px around it, the end marked), so breaks can be judged and joined by eye.
  python -I undriven.py <cache> <pdf> <out prefix>   -> <prefix>_N.jpg sheets, and a listing"""
import json, sys
sys.path.insert(0, '.')
import fitz
from PIL import Image, ImageDraw
import netlist, sim
cache, pdf, prefix = sys.argv[1], sys.argv[2], sys.argv[3]
s = sim.Sim(cache)
nl = json.load(open(cache + '/netlist.json'))
g, gates, manual = netlist.prepare(cache)
und = sorted(n for n in s.readers if not s.drivers[n] and n not in s.names)
pinpts = {(p['x'], p['y']) for c in nl['comps'] for p in c['pins']}
doc = fitz.open(pdf)[0]
cells, rows = [], []
for n in und:
    segs = nl['nets'][str(n)]
    # free ends: segment ends not touching another segment of this net
    pts = []
    for a in segs:
        for e in ((a[0], a[1]), (a[2], a[3])):
            touch = False
            for b in segs:
                if b is a:
                    continue
                if min(b[0], b[2]) - 8 <= e[0] <= max(b[0], b[2]) + 8 and min(b[1], b[3]) - 8 <= e[1] <= max(b[1], b[3]) + 8:
                    touch = True; break
            if not touch and not any(abs(e[0] - px) < 14 and abs(e[1] - py) < 14 for px, py in pinpts):
                pts.append((round(e[0]), round(e[1])))
    for (x, y) in pts:
        k = len(cells)
        pix = doc.get_pixmap(matrix=fitz.Matrix(2, 2), clip=fitz.Rect((x - 90) / 2, (y - 90) / 2, (x + 90) / 2, (y + 90) / 2))
        im = Image.frombytes("RGB", (pix.width, pix.height), pix.samples)
        d = ImageDraw.Draw(im); d.rectangle([0, 0, 70, 12], fill=(255, 255, 255)); d.text((2, 0), f"{k} n{n}", fill=(255, 0, 0))
        d.ellipse([im.width / 2 - 5, im.height / 2 - 5, im.width / 2 + 5, im.height / 2 + 5], outline=(255, 0, 0), width=2)
        cells.append(im); rows.append((k, n, x, y))
per = 40
for sh in range(0, len(cells), per):
    chunk = cells[sh:sh + per]; cw, ch = chunk[0].size; cols = 8
    sheet = Image.new("RGB", (cw * cols, ch * ((len(chunk) + cols - 1) // cols)), "white")
    for i, im in enumerate(chunk):
        sheet.paste(im, ((i % cols) * cw, (i // cols) * ch))
    sheet.save(f"{prefix}_{sh // per}.jpg", quality=85)
with open(prefix + ".txt", "w") as f:
    for r in rows:
        f.write("%d %d %d %d\n" % r)
print(len(und), "undriven nets,", len(cells), "free ends,", (len(cells) + per - 1) // per, "sheets")
