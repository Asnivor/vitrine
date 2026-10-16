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
        if any(inside(e, s[0], s[1]) and inside(e, s[2], s[3]) for e in erase):
            continue
        if any(inside(gt["box"], s[0], s[1], 5) and inside(gt["box"], s[2], s[3], 5) for gt in gates):
            continue
        if length(s) <= 140 and gate_back(k, s):
            continue
        keep.append((k, s)); chain.append(c)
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
    # no_join: points where wires cross (or a stray mark meets a wire) without connecting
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
                if not inside(box, x, y, MARGIN):
                    continue
                side = side_of(box, x, y)
                if gt["type"] in ("nor", "nor2", "inv", "invs", "buf"):
                    # a gate's inputs end inside its curved back: the side is where the wire goes
                    dx, dy = ox - x, oy - y
                    side = ("r" if dx > 0 else "l") if abs(dx) >= abs(dy) else ("d" if dy > 0 else "u")
                if "sides" in gt and side not in gt["sides"]:
                    continue  # (a manual component: only the sides it is wired on)
                # the wire must lead away from the symbol on that side, not run along it
                away = {"l": ox < x - 4, "r": ox > x + 4, "u": oy < y - 4, "d": oy > y + 4}[side]
                if not away and not gt["type"].startswith("pad"):
                    continue
                if side not in (gt.get("dir", "r"), OPP[gt.get("dir", "r")]) and gt["type"] in ("nor", "nor2", "inv", "invs"):
                    continue  # gates have no pins on their sides
                pins.append({"net": n, "x": x, "y": y, "side": side})
        seen = set(); uniq = []
        for p in pins:  # one pin per net and side
            if (p["net"], p["side"]) not in seen:
                seen.add((p["net"], p["side"])); uniq.append(p)
        pins = uniq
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
            ends = [p for p in c["pins"] if p["side"] in (("l", "r") if horiz else ("u", "d"))]
            a_side = [p for p in ends if p["side"] == ("l" if horiz else "u")]
            b_side = [p for p in ends if p["side"] == ("r" if horiz else "d")]
            if not a_side or not b_side:
                continue
            mid = (c["box"][1] + c["box"][3]) / 2 if horiz else (c["box"][0] + c["box"][2]) / 2
            key = (lambda p: abs(p["y"] - mid)) if horiz else (lambda p: abs(p["x"] - mid))
            ns = [min(a_side, key=key)["net"], min(b_side, key=key)["net"]]
            for a in ns[1:]:
                union[find(a)] = find(ns[0])
    # manual joins: checked against the drawing where the automatic trace broke a wire
    for x0, y0, x1, y1 in manual.get("joins", []):
        i, j = g.nearest(x0, y0), g.nearest(x1, y1)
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
        if out is not None and abs(out["x"] - tip[0]) + abs(out["y"] - tip[1]) <= 30:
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
            else:
                p["role"] = "r" if p["side"] == "d" else "top"
        return pins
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
