# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""For a net with several drivers: the paths between its first driver and each other one, and a
contact sheet of every junction (and gap join) on them, cropped from the scan, numbered. Then the
false ones go into manual.json's no_join by eye.
  python -I junctions.py <cache> <pdf> <net> <out.jpg>"""
import json, sys
from collections import deque
sys.path.insert(0, '.')
import fitz
from PIL import Image, ImageDraw
import netlist, sim
cache, pdf, out = sys.argv[1], sys.argv[2], sys.argv[4]
net = int(sys.argv[3]) if ',' not in sys.argv[3] else -1
g, gates, manual = netlist.prepare(cache)
adj = g.adj()
if ',' in sys.argv[3]:
    # two points: the path between them
    pins = [dict(zip(('x', 'y'), map(int, a.split(',')))) for a in sys.argv[3].split(';')]
else:
    s = sim.Sim(cache)
    pins = [p for c in s.drivers[net] for p in s.comps[c]['pins'] if p['net'] == net and p['role'] in ('out', 'q', 'nq')]
def seg_at(x, y):
    best, bi = 1e9, -1
    for i, (k, sg) in enumerate(g.segs):
        if min(sg[0], sg[2]) - 14 <= x <= max(sg[0], sg[2]) + 14 and min(sg[1], sg[3]) - 14 <= y <= max(sg[1], sg[3]) + 14:
            d = abs(x - (sg[0] + sg[2]) / 2) if k == 'v' else abs(y - (sg[1] + sg[3]) / 2)
            if d < best: best, bi = d, i
    return bi
start = seg_at(pins[0]['x'], pins[0]['y'])
prev = {start: None}; q = deque([start])
while q:
    i = q.popleft()
    for j in adj[i]:
        if j not in prev: prev[j] = i; q.append(j)
joints = {}
for p in pins[1:]:
    i = seg_at(p['x'], p['y'])
    while i is not None and prev.get(i) is not None:
        j = prev[i]
        a, b = g.segs[i], g.segs[j]
        if g.chain[i] is not None and g.chain[i] == g.chain[j]:
            i = j
            continue  # pieces of one line
        if a[0] != b[0]:
            v = a[1] if a[0] == 'v' else b[1]; h = b[1] if a[0] == 'v' else a[1]
            pt = (round((v[0] + v[2]) / 2), round((h[1] + h[3]) / 2))
        else:
            # a collinear join: the gap's middle
            sa, sb = a[1], b[1]
            pt = (round((min(sa[2], sb[2]) + max(sa[0], sb[0])) / 2), round((min(sa[3], sb[3]) + max(sa[1], sb[1])) / 2))
        if a[0] != b[0] and g.has_dot(*pt):
            i = j
            continue  # a drawn junction dot
        if a[0] == b[0] and abs(sa[0] - sb[2]) + abs(sb[0] - sa[2]) < 0:
            pass
        joints.setdefault(pt, set()).add(f"{p['x']},{p['y']}")
        i = j
doc = fitz.open(pdf)[0]
pts = sorted(joints)
print(len(pins), "drivers;", len(pts), "joins on the paths")
cells = []
for n, (x, y) in enumerate(pts):
    pix = doc.get_pixmap(matrix=fitz.Matrix(3, 3), clip=fitz.Rect((x - 45) / 2, (y - 45) / 2, (x + 45) / 2, (y + 45) / 2))
    im = Image.frombytes("RGB", (pix.width, pix.height), pix.samples)
    d = ImageDraw.Draw(im); d.rectangle([0, 0, 60, 14], fill=(255, 255, 255)); d.text((2, 1), f"{n}", fill=(255, 0, 0))
    d.ellipse([im.width / 2 - 4, im.height / 2 - 4, im.width / 2 + 4, im.height / 2 + 4], outline=(255, 0, 0))
    cells.append(im)
    print(n, x, y)
if cells:
    cw, ch = cells[0].size; cols = 10
    sheet = Image.new("RGB", (cw * cols, ch * ((len(cells) + cols - 1) // cols)), "white")
    for n, im in enumerate(cells):
        sheet.paste(im, ((n % cols) * cw, (n // cols) * ch))
    sheet.save(out, quality=88)
