# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Finds the gate symbols on a scanned CAD logic drawing by template matching (numpy FFT correlation),
in four orientations. Templates are cut from the drawing itself: the largest connected shape in a
given crop. Coordinates are the tracer's native pixels (tracer.py's ink.png).

  python -I gates.py template <cache> <name> x0,y0,x1,y1        # cut a template into <cache>/tpl/
  python -I gates.py detect <cache> [threshold]                  # every template, every rotation
  python -I gates.py show <cache> <out.jpg> x0,y0,x1,y1          # the detections over a crop
"""
import json, os, sys, warnings
from collections import deque

import numpy as np
from PIL import Image, ImageDraw

warnings.filterwarnings("ignore")
Image.MAX_IMAGE_PIXELS = None
SCALE = 2  # matching runs at half resolution
STRAY_MAX = 0.03  # the share of a symbol's clear space that may be inked (a label letter, a speck)


def load_ink(cache):
    return np.array(Image.open(os.path.join(cache, "ink.png"))) < 128


def largest_component(a):
    """The largest 8-connected component of a small boolean array."""
    lab = np.zeros(a.shape, np.int32)
    best, best_n, n = 0, 0, 0
    for y, x in zip(*np.nonzero(a)):
        if lab[y, x]:
            continue
        n += 1
        q = deque([(y, x)]); lab[y, x] = n; size = 0
        while q:
            cy, cx = q.popleft(); size += 1
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = cy + dy, cx + dx
                    if 0 <= ny < a.shape[0] and 0 <= nx < a.shape[1] and a[ny, nx] and not lab[ny, nx]:
                        lab[ny, nx] = n; q.append((ny, nx))
        if size > best_n:
            best, best_n = n, size
    return lab == best


def downsample(a):
    h, w = a.shape[0] // SCALE * SCALE, a.shape[1] // SCALE * SCALE
    return a[:h, :w].reshape(h // SCALE, SCALE, w // SCALE, SCALE).max(axis=(1, 3))


def dilate(a, r=1):
    out = a.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            out |= np.roll(np.roll(a, dy, 0), dx, 1)
    return out


def cmd_template(cache, name, box):
    x0, y0, x1, y1 = box
    ink = load_ink(cache)[y0:y1, x0:x1]
    shape = largest_component(ink)
    ys, xs = np.nonzero(shape)
    shape = shape[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    os.makedirs(os.path.join(cache, "tpl"), exist_ok=True)
    np.save(os.path.join(cache, "tpl", name + ".npy"), shape)
    Image.fromarray(((~shape) * 255).astype(np.uint8)).resize((shape.shape[1] * 3, shape.shape[0] * 3), Image.NEAREST).save(
        os.path.join(cache, "tpl", name + ".png"))
    print(name, "template", shape.shape[1], "x", shape.shape[0], "at", x0 + xs.min(), y0 + ys.min())


def interior(t):
    """The template's enclosed space, kept 4 px clear of its strokes: what a flood fill from outside
    its bounding box can't reach."""
    p = np.pad(t, 1)
    outside = np.zeros(p.shape, bool)
    outside[0, :] = outside[-1, :] = outside[:, 0] = outside[:, -1] = True
    free = ~p
    while True:
        grown = outside | (dilate(outside, 1) & free)
        if (grown == outside).all():
            break
        outside = grown
    inside = ~outside & free
    inside &= ~dilate(p, 4)
    return inside[1:-1, 1:-1]


def longest_run(v):
    best = cur = 0
    for x in v:
        cur = cur + 1 if x else 0
        best = max(best, cur)
    return best


def crossed(win, inset=12, share=0.55):
    """True if a straight run of ink crosses most of a box's inside."""
    inner = win[inset:-inset, inset:-inset]
    if inner.size == 0:
        return False
    h, w = inner.shape
    return any(longest_run(r) > share * w for r in inner) or any(longest_run(c) > share * h for c in inner.T)


def wires_run_on(ink, x, y, w, h, reach=14):
    """True if ink carries on past a box's corners along its sides: a rectangle of crossing wires."""
    runs = 0
    for cx, cy, dx, dy in ((x, y, -1, 0), (x, y, 0, -1), (x + w - 1, y, 1, 0), (x + w - 1, y, 0, -1),
                           (x, y + h - 1, -1, 0), (x, y + h - 1, 0, 1), (x + w - 1, y + h - 1, 1, 0), (x + w - 1, y + h - 1, 0, 1)):
        hits = 0
        for i in range(6, reach):
            px, py = cx + dx * i, cy + dy * i
            if 0 <= py < ink.shape[0] and 0 <= px < ink.shape[1] and ink[max(0, py - 3):py + 4, max(0, px - 3):px + 4].any():
                hits += 1
        if hits >= reach - 8:
            runs += 1
    return runs >= 2


def correlate(img, ker, tile=2048):
    """Valid cross-correlation of img with ker (both float), tiled through rfft2."""
    kh, kw = ker.shape
    H, W = img.shape
    out = np.zeros((H - kh + 1, W - kw + 1), np.float32)
    step_y, step_x = tile - kh + 1, tile - kw + 1
    K = np.fft.rfft2(ker[::-1, ::-1], s=(tile, tile))
    for ty in range(0, H - kh + 1, step_y):
        for tx in range(0, W - kw + 1, step_x):
            block = np.zeros((tile, tile), np.float32)
            b = img[ty:ty + tile, tx:tx + tile]
            block[:b.shape[0], :b.shape[1]] = b
            r = np.fft.irfft2(np.fft.rfft2(block) * K, s=(tile, tile))
            r = r[kh - 1:, kw - 1:]  # valid part
            hh = min(step_y, out.shape[0] - ty); ww = min(step_x, out.shape[1] - tx)
            out[ty:ty + hh, tx:tx + ww] = r[:hh, :ww]
    return out


ROT = {"r": 0, "u": 1, "l": 2, "d": 3}  # template drawn facing right (or upright); k quarter turns anticlockwise


def cmd_detect(cache, threshold):
    ink = downsample(load_ink(cache))
    img = dilate(ink, 1).astype(np.float32)
    tdir = os.path.join(cache, "tpl")
    found = []
    for f in sorted(os.listdir(tdir)):
        if not f.endswith(".npy"):
            continue
        name = f[:-4]
        base = np.load(os.path.join(tdir, f))
        rots = ROT if not name.startswith("box") else {"r": 0}
        for d, k in rots.items():
            t = downsample(np.rot90(base, k))
            n = t.sum()
            score = correlate(img, t.astype(np.float32)) / n
            # inked area under the template's bounding box: a symbol sits in clear space
            ys, xs = np.nonzero(score >= threshold)
            for y, x in zip(ys, xs):
                found.append((float(score[y, x]), name, d, int(x) * SCALE, int(y) * SCALE, t.shape[1] * SCALE, t.shape[0] * SCALE))
        print(name, "done", len(found), flush=True)
    # non-maximum suppression: keep the best of overlapping detections
    found.sort(reverse=True)
    keep = []
    for s, name, d, x, y, w, h in found:
        cx, cy = x + w / 2, y + h / 2
        if any(abs(cx - (k[3] + k[5] / 2)) < max(w, k[5]) * 0.6 and abs(cy - (k[4] + k[6] / 2)) < max(h, k[6]) * 0.6 for k in keep):
            continue
        keep.append((s, name, d, x, y, w, h))
    # a symbol's empty space (inside its outline, away from the strokes) must be clear: rectangles
    # made by crossing wires, and lettering, are not symbols
    full = load_ink(cache)
    clear = {}
    for f in os.listdir(tdir):
        if f.endswith(".npy"):
            base = np.load(os.path.join(tdir, f))
            for d, k in ROT.items():
                t = np.rot90(base, k)
                clear[(f[:-4], d)] = interior(t)
    gates = []
    for s, name, d, x, y, w, h in keep:
        m = clear[(name, d)]
        win = full[y:y + m.shape[0], x:x + m.shape[1]]
        if win.shape != m.shape:
            continue
        if name.startswith("box"):
            # a cell's inside holds only short lettering; a rectangle of wires has lines across it
            if crossed(win) or wires_run_on(full, x, y, m.shape[1], m.shape[0]):
                continue
            if win[12:-12, 12:-12].sum() < 30:
                continue  # every cell is lettered inside (T, Dc, N.E, D1...); an empty one is wiring
            stray = 0.0
        else:
            stray = (win & m).sum() / max(1, m.sum())
            if stray > (0.12 if name.startswith("pad") else STRAY_MAX):
                continue
        if name in ("boxt", "boxd"):
            # a T flip-flop has one input on its left (T, halfway down); a Dc latch has a second, the
            # data, near the top
            h = m.shape[0]
            stub = full[y + int(h * 0.18):y + int(h * 0.36), max(0, x - 14):x - 2]
            name = "boxd" if stub.any(axis=1).sum() >= 2 and stub.any(axis=0).sum() >= 8 else "boxt"
        gates.append({"type": name, "dir": d, "box": [x, y, x + m.shape[1], y + m.shape[0]], "score": round(s, 3),
                      "stray": round(float(stray), 3)})
    json.dump(gates, open(os.path.join(cache, "gates.json"), "w"), indent=0)
    from collections import Counter
    json.dump(gates, open(os.path.join(cache, "gates.json"), "w"), indent=0)
    print(len(gates), "symbols:", dict(Counter((g["type"], g["dir"]) for g in gates)))


def cmd_show(cache, out, box):
    x0, y0, x1, y1 = box
    im = Image.open(os.path.join(cache, "ink.png")).convert("RGB").crop((x0, y0, x1, y1))
    dr = ImageDraw.Draw(im)
    for g in json.load(open(os.path.join(cache, "gates.json"))):
        a, b, c, d = g["box"]
        if c < x0 or a > x1 or d < y0 or b > y1:
            continue
        dr.rectangle([a - x0, b - y0, c - x0, d - y0], outline=(230, 0, 0), width=3)
        dr.text((a - x0 + 3, b - y0 + 3), f"{g['type']}/{g['dir']} {g['score']}", fill=(200, 0, 0))
    im.save(out, quality=88)


if __name__ == "__main__":
    c = sys.argv[1]
    if c == "template":
        cmd_template(sys.argv[2], sys.argv[3], list(map(int, sys.argv[4].split(","))))
    elif c == "detect":
        cmd_detect(sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 0.9)
    elif c == "show":
        cmd_show(sys.argv[2], sys.argv[3], list(map(int, sys.argv[4].split(","))))
