# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Builds a netlist from the tracer's wire segments and gates.py's symbols: every wire net, and every
symbol's pins (the net ends touching its box, given roles by the side they meet). Manual additions
(pins, named nets, extra components, regions to ignore) come from <cache>/manual.json.

  python -I netlist.py build <cache>                       # -> <cache>/netlist.json
  python -I netlist.py show <cache> <out.jpg> x0,y0,x1,y1  # gates, their pins and roles over a crop
  python -I netlist.py net <cache> x,y                     # the net at a point: its members
"""
import json, os, sys, warnings

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tracer  # noqa: E402
from tracer import length  # noqa: E402

warnings.filterwarnings("ignore")
Image.MAX_IMAGE_PIXELS = None
MARGIN = 12  # how far outside a symbol's box a wire end still counts as its pin


def inside(box, x, y, m=0):
    return box[0] - m <= x <= box[2] + m and box[1] - m <= y <= box[3] + m


def load_manual(cache):
    p = os.path.join(cache, "manual.json")
    return json.load(open(p)) if os.path.exists(p) else {}


def prepare(cache):
    """The wire graph as the netlist sees it (symbol outlines, annotations and gate backs dropped,
    manual cuts applied), with the symbols and the manual corrections."""
    g = tracer.Graph(cache)
    gates = json.load(open(os.path.join(cache, "gates.json")))
    manual = load_manual(cache)
    for r in manual.get("ignore", []):
        gates = [s for s in gates if not inside(r, (s["box"][0] + s["box"][2]) / 2, (s["box"][1] + s["box"][3]) / 2)]
    # retype: symbols the detector took for another of similar shape (an inverter whose bubble it
    # missed, taken for a buffer), by their box's top-left corner
    for x, y, t in manual.get("retype", []):
        for gt in gates:
            if abs(gt["box"][0] - x) <= 6 and abs(gt["box"][1] - y) <= 6:
                gt["type"] = t
    gates += manual.get("components", [])
    # symbol outlines are not wires: drop segments lying within a symbol's box
    def gate_back(k, s):
        """A segment along a NOR's back: gates with many inputs extend the back line past the
        symbol (and a wire must not join through it)."""
        for gt in gates:
            if gt["type"] not in ("nor", "nor2"):
                continue
            x0, y0, x1, y1 = gt["box"]; d = gt.get("dir", "r")
            if d in ("r", "l") and k == "v":
                bx = x0 + 10 if d == "r" else x1 - 10
                if abs(s[0] - bx) <= 26 and y0 - 70 <= min(s[1], s[3]) and max(s[1], s[3]) <= y1 + 70:
                    return True
            if d in ("u", "d") and k == "h":
                by = y1 - 10 if d == "u" else y0 + 10
                if abs(s[1] - by) <= 26 and x0 - 70 <= min(s[0], s[2]) and max(s[0], s[2]) <= x1 + 70:
                    return True
        return False

    erase = manual.get("erase", [])  # annotations (pencil, pen) checked by eye: no wire inside
    keep, chain = [], []
    for (k, s), c in zip(g.segs, g.chain):
        # (an erase box with a fifth value "h" or "v" drops only lines of that direction: a
        # crease across a sheet takes the wires crossing it with it otherwise)
        if any(inside(e[:4], s[0], s[1]) and inside(e[:4], s[2], s[3]) and (len(e) < 5 or e[4] == k) for e in erase):
            continue
        if any(inside(gt["box"], s[0], s[1], 10) and inside(gt["box"], s[2], s[3], 10) for gt in gates):
            continue
        if length(s) <= 140 and gate_back(k, s):
            continue
        keep.append((k, s)); chain.append(c)
    # wires: stretches too faint to be found, drawn in by hand (checked against the scan)
    for w in manual.get("wires", []):
        kind = "h" if abs(w[2] - w[0]) >= abs(w[3] - w[1]) else "v"
        keep.append((kind, [float(v) for v in w])); chain.append(None)
    g.segs, g.chain = keep, chain
    g.compute_real_ends()
    g.blockers = [gt["box"] for gt in gates]
    g._adj = None
    adj = g.adj()
    # cuts: every join between a wire through the first point and a wire through the second
    def through(x, y, r=6):
        out = set()
        for i, (k, s) in enumerate(g.segs):
            if min(s[0], s[2]) - r <= x <= max(s[0], s[2]) + r and min(s[1], s[3]) - r <= y <= max(s[1], s[3]) + r:
                out.add(i)
        return out
    # A crease (an erase box limited to one direction) breaks the wires crossing it: join the pieces
    # ending at it from either side, in line
    for e in erase:
        if len(e) < 5:
            continue
        cross = "v" if e[4] == "h" else "h"
        near = []
        for i, (k, sg) in enumerate(g.segs):
            if k != cross:
                continue
            for end in ((sg[0], sg[1]), (sg[2], sg[3])):
                if inside(e[:4], end[0], end[1], 14):
                    near.append((i, end, sg))
        for a_i, a_end, a_sg in near:
            for b_i, b_end, b_sg in near:
                if a_i >= b_i:
                    continue
                if cross == "v" and abs(a_end[0] - b_end[0]) <= 5 and abs(a_end[1] - b_end[1]) <= 70 and                         (min(a_sg[1], a_sg[3]) < b_end[1]) != (min(b_sg[1], b_sg[3]) < a_end[1]):
                    adj[a_i].add(b_i); adj[b_i].add(a_i)
                if cross == "h" and abs(a_end[1] - b_end[1]) <= 5 and abs(a_end[0] - b_end[0]) <= 70:
                    adj[a_i].add(b_i); adj[b_i].add(a_i)
    # A circled cross (pad) where two wires cross is a crossunder: they don't connect there (and
    # the cross's own strokes would join them otherwise)
    for gt in gates:
        if not gt["type"].startswith("pad"):
            continue
        x0, y0, x1, y1 = gt["box"]
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        inside_pad = through(cx, cy, (x1 - x0) / 2 + 4)
        for i in inside_pad:
            for j in inside_pad:
                if g.segs[i][0] != g.segs[j][0]:
                    adj[i].discard(j)
    # no_join: points where wires cross (or a stray mark meets a wire) without connecting; a
    # no_join point inside a gap also stops the facing-ends rule below from bridging it
    for x, y in manual.get("no_join", []):
        near = through(x, y, 8)
        for i in near:
            for j in near:
                if g.segs[i][0] != g.segs[j][0]:
                    adj[i].discard(j)
    for x0, y0, x1, y1 in manual.get("cuts", []):
        a_set, b_set = through(x0, y0), through(x1, y1)
        if not a_set or not b_set:
            print("cut", (x0, y0, x1, y1), "is not on a wire at both ends")
        for i in a_set:
            for j in b_set - a_set:
                adj[i].discard(j); adj[j].discard(i)
    return g, gates, manual


def build(cache):
    global INK
    INK = np.array(Image.open(os.path.join(cache, "ink.png"))) < 128
    g, gates, manual = prepare(cache)
    adj = g.adj()
    # nets: connected components
    net_of = [-1] * len(g.segs)
    nets = []
    for i in range(len(g.segs)):
        if net_of[i] >= 0:
            continue
        stack = [i]; net_of[i] = len(nets); members = []
        while stack:
            j = stack.pop(); members.append(j)
            for k in adj[j]:
                if net_of[k] < 0:
                    net_of[k] = len(nets); stack.append(k)
        nets.append(members)
    ends = {n: g.ends(m) for n, m in enumerate(nets)}
    # pins: net ends at each symbol's box
    comps = []
    for ci, gt in enumerate(gates):
        box = gt["box"]
        pins = []
        for n, es in ends.items():
            if all(inside(box, sg[0], sg[1], 24) and inside(box, sg[2], sg[3], 24) for sg in (g.segs[i][1] for i in nets[n])):
                continue  # a fragment of the symbol's own drawing (an inversion bubble), not a wire
            for (x, y, ox, oy) in es:
                if not inside(box, x, y, MARGIN + (18 if gt["type"].startswith("box") else 0)):
                    continue
                side = side_of(box, x, y)
                if gt["type"] in ("nor", "nor2", "inv", "invs", "buf") or gt["type"].startswith("pad") or gt["type"].startswith("box"):
                    # a gate's inputs end inside its curved back: the side is where the wire goes
                    dx, dy = ox - x, oy - y
                    side = ("r" if dx > 0 else "l") if abs(dx) >= abs(dy) else ("d" if dy > 0 else "u")
                    if gt["type"].startswith("box"):
                        # a cell's pins meet its edges: a wire end above or below it (its lettering, a
                        # bubble's scrap) is a pin only on that edge, and one beside it only within
                        # its height
                        bx0, by0, bx1, by1 = box
                        if side in ("l", "r") and not (by0 - 4 <= y <= by1 + 4):
                            continue
                        if side in ("u", "d") and not (bx0 - 4 <= x <= bx1 + 4):
                            continue
                        if side == "u" and y < by0 - 14:
                            continue
                if "sides" in gt and side not in gt["sides"]:
                    continue  # (a manual component: only the sides it is wired on)
                # the wire must lead away from the symbol on that side, not run along it
                away = {"l": ox < x - 4, "r": ox > x + 4, "u": oy < y - 4, "d": oy > y + 4}[side]
                if not away and not gt["type"].startswith("pad"):
                    continue
                if side not in (gt.get("dir", "r"), OPP[gt.get("dir", "r")]) and gt["type"] in ("nor", "nor2", "inv", "invs"):
                    continue  # gates have no pins on their sides
                pins.append({"net": n, "x": x, "y": y, "side": side})
        if gt["type"] in ("nor", "nor2"):
            # Gates with many inputs extend their back line past the symbol: wire ends meeting the
            # back's line beyond the box, coming from behind, are inputs too - where the back line is
            # really drawn out that far (ink all along it)
            d = gt.get("dir", "r"); x0, y0, x1, y1 = box

            def back_drawn(x, y):
                if d in ("u", "d"):
                    a, b = sorted((x, x0 if x < x0 else x1))
                    band = INK[int(y) - 16:int(y) + 17, int(a):int(b) + 1]
                    return band.size and band.any(axis=0).mean() >= 0.8
                a, b = sorted((y, y0 if y < y0 else y1))
                band = INK[int(a):int(b) + 1, int(x) - 16:int(x) + 17]
                return band.size and band.any(axis=1).mean() >= 0.8
            for n, es in ends.items():
                for (x, y, ox, oy) in es:
                    if d == "d" and x0 - 110 <= x <= x1 + 110 and not (x0 <= x <= x1) and abs(y - (y0 + 10)) <= 16 and oy < y - 10:
                        if back_drawn(x, y): pins.append({"net": n, "x": x, "y": y, "side": "u"})
                    if d == "u" and x0 - 110 <= x <= x1 + 110 and not (x0 <= x <= x1) and abs(y - (y1 - 10)) <= 16 and oy > y + 10:
                        if back_drawn(x, y): pins.append({"net": n, "x": x, "y": y, "side": "d"})
                    if d == "r" and y0 - 110 <= y <= y1 + 110 and not (y0 <= y <= y1) and abs(x - (x0 + 10)) <= 16 and ox < x - 10:
                        if back_drawn(x, y): pins.append({"net": n, "x": x, "y": y, "side": "l"})
                    if d == "l" and y0 - 110 <= y <= y1 + 110 and not (y0 <= y <= y1) and abs(x - (x1 - 10)) <= 16 and ox > x + 10:
                        if back_drawn(x, y): pins.append({"net": n, "x": x, "y": y, "side": "r"})
        seen = set(); uniq = []
        for p in pins:  # one pin per net and side
            if (p["net"], p["side"]) not in seen:
                seen.add((p["net"], p["side"])); uniq.append(p)
        pins = uniq
        if "pins" in gt:
            # a hand-placed component's pins, given as [role, x, y] on the wire each meets
            pins = []
            for role, px, py in gt["pins"]:
                best, bn = 1e9, None
                for n, m in enumerate(nets):
                    for i in m:
                        sg = g.segs[i][1]
                        dx = max(min(sg[0], sg[2]) - px, 0, px - max(sg[0], sg[2]))
                        dy = max(min(sg[1], sg[3]) - py, 0, py - max(sg[1], sg[3]))
                        if dx + dy < best:
                            best, bn = dx + dy, n
                if best <= 12:
                    pins.append({"net": bn, "x": px, "y": py, "side": side_of(box, px, py), "role": role})
                else:
                    print("pin", gt.get("id"), role, (px, py), "is on no wire")
            comps.append({"id": gt["id"], "type": gt["type"], "dir": gt.get("dir", "r"), "box": box, "pins": pins})
            continue
        comps.append({"id": gt.get("id", f"{gt['type']}{ci}"), "type": gt["type"], "dir": gt.get("dir", "r"), "box": box,
                      "pins": assign_roles(gt, pins)})
    # pads join the nets on either side
    union = list(range(len(nets)))

    def find(a):
        while union[a] != a:
            union[a] = union[union[a]]; a = union[a]
        return a
    for c in comps:
        if c["type"].startswith("pad"):
            # a pad cell connects along its own line only (left to right, or top to bottom): a wire
            # passing across it, as the N.ADEN line does past the address pins' cells, is not joined
            horiz = c.get("dir", "r") in ("r", "l")
            pad_ends = [p for p in c["pins"] if p["side"] in (("l", "r") if horiz else ("u", "d"))]
            a_side = [p for p in pad_ends if p["side"] == ("l" if horiz else "u")]
            b_side = [p for p in pad_ends if p["side"] == ("r" if horiz else "d")]
            if not a_side or not b_side:
                continue
            mid = (c["box"][1] + c["box"][3]) / 2 if horiz else (c["box"][0] + c["box"][2]) / 2
            key = (lambda p: abs(p["y"] - mid)) if horiz else (lambda p: abs(p["x"] - mid))
            ns = [min(a_side, key=key)["net"], min(b_side, key=key)["net"]]
            for a in ns[1:]:
                union[find(a)] = find(ns[0])
    # Facing free ends: two nets whose free line ends face each other along one line, a short gap
    # apart, with no symbol between, are one wire the scan broke (at a bubble, a faint stretch, a
    # crease). Pins don't count as free ends.
    pin_pts = [(p["x"], p["y"]) for c in comps for p in c["pins"]]
    free = []
    for n, es in ends.items():
        for (x, y, ox, oy) in es:
            at_pin = any(abs(x - px) <= 10 and abs(y - py) <= 10 for px, py in pin_pts)
            dx, dy = x - ox, y - oy
            if abs(dx) >= abs(dy):
                free.append((n, "h", x, y, 1 if dx > 0 else -1, at_pin))
            else:
                free.append((n, "v", x, y, 1 if dy > 0 else -1, at_pin))
    def blocked(x0, y0, x1, y1):
        mx, my = (x0 + x1) / 2, (y0 + y1) / 2
        return any(gt["box"][0] - 2 <= mx <= gt["box"][2] + 2 and gt["box"][1] - 2 <= my <= gt["box"][3] + 2
                   for gt in gates if not gt["type"].startswith("pad"))
    FACE_GAP = 70
    for i, (n, k, x, y, d, p1) in enumerate(free):
        for (m, k2, x2, y2, d2, p2) in free[i + 1:]:
            if m == n or k2 != k or d2 != -d or (p1 and p2):
                continue
            if k == "h":
                gap, off = (x2 - x) * d, abs(y2 - y)
            else:
                gap, off = (y2 - y) * d, abs(x2 - x)
            if 0 <= gap <= FACE_GAP and off <= 6 and not blocked(x, y, x2, y2) and not any(
                    abs(nx - (x + x2) / 2) <= 8 + abs(x2 - x) / 2 and abs(ny - (y + y2) / 2) <= 8 + abs(y2 - y) / 2
                    for nx, ny in manual.get("no_join", [])):
                union[find(m)] = find(n)
    # manual joins: checked against the drawing where the automatic trace broke a wire
    for x0, y0, x1, y1 in manual.get("joins", []):
        def seg_near(x, y):
            best, bi = 1e9, -1
            for i, (k, sg) in enumerate(g.segs):
                dx = max(min(sg[0], sg[2]) - x, 0, x - max(sg[0], sg[2]))
                dy = max(min(sg[1], sg[3]) - y, 0, y - max(sg[1], sg[3]))
                if dx + dy < best:
                    best, bi = dx + dy, i
            return bi if best <= 12 else -1
        i, j = seg_near(x0, y0), seg_near(x1, y1)
        if i < 0 or j < 0:
            print("join", (x0, y0, x1, y1), "is not on a wire at both ends")
            continue
        union[find(net_of[i])] = find(net_of[j])
    for c in comps:
        for p in c["pins"]:
            p["net"] = find(p["net"])
    names = {}
    for nm, (x, y) in manual.get("names", {}).items():
        i = g.nearest(x, y)
        if i < 0:
            print("name", nm, "at", x, y, "is on no wire")
            continue
        names[find(net_of[i])] = nm
    out = {"comps": [c for c in comps if not c["type"].startswith("pad")], "names": {str(k): v for k, v in names.items()},
           "nets": {str(find(n)): [] for n in range(len(nets))}}
    for n, m in enumerate(nets):
        out["nets"][str(find(n))] += [list(map(float, g.segs[i][1])) for i in m]
    json.dump(out, open(os.path.join(cache, "netlist.json"), "w"))
    from collections import Counter
    print(len(out["comps"]), "components,", len(set(out["nets"])), "nets;",
          "pins per type:", dict(Counter((c["type"], len(c["pins"])) for c in out["comps"])))


def side_of(box, x, y):
    d = {"l": abs(x - box[0]), "r": abs(x - box[2]), "u": abs(y - box[1]), "d": abs(y - box[3])}
    return min(d, key=d.get)


OPP = {"r": "l", "l": "r", "u": "d", "d": "u"}


def assign_roles(gt, pins):
    t, d = gt["type"], gt.get("dir", "r")
    if t.startswith("pad"):
        return pins
    if t in ("nor", "nor2", "inv", "invs", "buf"):
        box = gt["box"]
        # the output is the wire at the point of the symbol (its bubble), mid-way across its tip;
        # inputs come in on its back. Anything else touching the box is a wire passing by.
        cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
        tip = {"r": (box[2], cy), "l": (box[0], cy), "u": (cx, box[1]), "d": (cx, box[3])}[d]
        outs = [p for p in pins if p["side"] == d]
        out = min(outs, key=lambda p: abs(p["x"] - tip[0]) + abs(p["y"] - tip[1]), default=None)
        keep = []
        if out is not None and abs(out["x"] - tip[0]) + abs(out["y"] - tip[1]) <= 60:
            out["role"] = "out"
            keep.append(out)
        back = {"r": (box[0], cy), "l": (box[2], cy), "u": (cx, box[3]), "d": (cx, box[1])}[d]
        ins = [p for p in pins if p["side"] == OPP[d]]
        if t in ("inv", "invs", "buf") and ins:
            # one input, at the middle of the back
            ins = [min(ins, key=lambda p: abs(p["x"] - back[0]) + abs(p["y"] - back[1]))]
        for p in ins:
            p["role"] = "in"
            keep.append(p)
        for p in pins:
            if False:
                pass
            elif p["side"] not in (d, OPP[d]) and t == "buf":
                p["role"] = "en"
                keep.append(p)
        return keep
    if t.startswith("box"):
        box = gt["box"]; h = box[3] - box[1]
        for p in pins:
            f = (p["y"] - box[1]) / h
            if p["side"] == "r":
                p["role"] = "q" if f < 0.45 else "nq"
            elif p["side"] == "l":
                if t == "boxt":
                    p["role"] = "t"
                elif t == "boxd":
                    p["role"] = "d" if f < 0.36 else "c"
                elif t == "boxe":
                    p["role"] = "e" if f < 0.3 else ("ne" if f < 0.55 else "ck")
                elif t == "boxdd":
                    p["role"] = "d1" if f < 0.3 else ("d2" if f < 0.5 else "ck")
                elif t == "boxsel":
                    p["role"] = ["g", "ng", "ne", "nf"][min(3, int(f * 4))]
                else:
                    p["role"] = "in"
            elif p["side"] == "d":
                p["role"] = "r"
            else:
                # On the latch cells the Q output can leave through the top, at the right; anything
                # else above a cell is its lettering
                p["role"] = "q" if t == "boxd" and (p["x"] - box[0]) > 0.6 * (box[2] - box[0]) else "top"
        return [p for p in pins if p["role"] != "top"]
    for p in pins:
        p.setdefault("role", p["side"])
    return pins


def show(cache, out, box):
    x0, y0, x1, y1 = box
    nl = json.load(open(os.path.join(cache, "netlist.json")))
    im = Image.open(os.path.join(cache, "ink.png")).convert("RGB").crop((x0, y0, x1, y1))
    dr = ImageDraw.Draw(im)
    rc = {"out": (230, 0, 0), "q": (230, 0, 0), "nq": (230, 120, 0), "in": (0, 140, 0), "en": (200, 0, 200)}
    for c in nl["comps"]:
        a, b, cc, d = c["box"]
        if cc < x0 or a > x1 or d < y0 or b > y1:
            continue
        dr.rectangle([a - x0, b - y0, cc - x0, d - y0], outline=(0, 0, 230), width=2)
        for p in c["pins"]:
            col = rc.get(p["role"], (0, 120, 200))
            dr.ellipse([p["x"] - x0 - 7, p["y"] - y0 - 7, p["x"] - x0 + 7, p["y"] - y0 + 7], outline=col, width=3)
            dr.text((p["x"] - x0 + 8, p["y"] - y0 - 14), f"{p['role']}:{p['net']}", fill=col)
    im.save(out, quality=90)


if __name__ == "__main__":
    c = sys.argv[1]
    if c == "build":
        build(sys.argv[2])
    elif c == "show":
        show(sys.argv[2], sys.argv[3], list(map(int, sys.argv[4].split(","))))
