# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import json, sys
from PIL import Image, ImageDraw
Image.MAX_IMAGE_PIXELS = None
cache, net, out = sys.argv[1], sys.argv[2], sys.argv[3]
x0, y0, x1, y1 = map(int, sys.argv[4].split(','))
nl = json.load(open(cache + '/netlist.json'))
im = Image.open(cache + '/ink.png').convert('RGB').crop((x0, y0, x1, y1)); dr = ImageDraw.Draw(im)
for a, b, c, d in nl['nets'][net]:
    dr.line([(a - x0, b - y0), (c - x0, d - y0)], fill=(255, 0, 0), width=4)
im.save(out, quality=88)
