# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Crop the original scan (ink coordinates, 2 px per pt) at 2x, with a light grid every 100 ink px."""
import sys, fitz
from PIL import Image, ImageDraw
x0, y0, x1, y1 = map(int, sys.argv[2].split(','))
p = fitz.open(sys.argv[1])[0]
pix = p.get_pixmap(matrix=fitz.Matrix(2, 2), clip=fitz.Rect(x0 / 2, y0 / 2, x1 / 2, y1 / 2))
pix.save(sys.argv[3])
im = Image.open(sys.argv[3]).convert('RGB'); dr = ImageDraw.Draw(im)
for gx in range((x0 // 100 + 1) * 100, x1, 100):
    dr.line([(gx - x0, 0), (gx - x0, 8)], fill=(255, 0, 0), width=2); dr.text((gx - x0 + 2, 8), str(gx), fill=(255, 0, 0))
for gy in range((y0 // 100 + 1) * 100, y1, 100):
    dr.line([(0, gy - y0), (8, gy - y0)], fill=(255, 0, 0), width=2); dr.text((10, gy - y0 - 5), str(gy), fill=(255, 0, 0))
im.save(sys.argv[3])
