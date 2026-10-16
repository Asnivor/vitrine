# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import json, sys
from PIL import Image, ImageDraw
Image.MAX_IMAGE_PIXELS = None
cache, net, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
box = tuple(map(int, sys.argv[4].split(','))) if len(sys.argv) > 4 else (0, 0, 12000, 6200)
nl = json.load(open(cache + '/netlist.json'))
im = Image.open(cache + '/ink.png').convert('RGB'); dr = ImageDraw.Draw(im)
w = max(3, (box[2] - box[0]) // 600)
for a, b, c, d in nl['nets'][str(net)]:
    dr.line([(a, b), (c, d)], fill=(255, 0, 0), width=w)
for c in nl['comps']:
    for p in c['pins']:
        if p['net'] == net:
            r = 4 * w
            dr.ellipse([p['x'] - r, p['y'] - r, p['x'] + r, p['y'] + r], outline=(0, 160, 0) if p['role'] in ('out', 'q', 'nq') else (0, 0, 255), width=w)
im = im.crop(box); im.thumbnail((2400, 2400)); im.save(out, quality=85)
