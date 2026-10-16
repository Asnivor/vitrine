# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A net tracer for a scanned CAD logic drawing: extracts horizontal and vertical wire segments and
junction dots, links them (corners and T-junctions connect; crossings connect only at a dot) and
follows a net from a point. Coordinates are native image pixels.

  python -I tracer.py build <pdf> <cache dir>              # extract segments and dots once
  python -I tracer.py trace <cache dir> x,y [x,y ...]       # the net(s) at those points
  python -I tracer.py show <cache dir> <out.jpg> x0,y0,x1,y1 [net seeds...]   # a crop, nets drawn in red
"""
import json, os, sys, warnings
from collections import defaultdict

warnings.filterwarnings("ignore")

import numpy as np
from PIL import Image, ImageDraw

Image.MAX_IMAGE_PIXELS = None

MIN_RUN = 16      # shortest wire run, px
DARK = 30          # contrast of solid ink
SOLID = 0.7       # share of a wire that must be dark ink
CHUNK = 240       # longest straight piece of a long wire, px
TOL = 6           # how near counts as touching
DOT_FILL = 0.96   # a dot: this share of a 7x7 window inked (a 3 px wire, or a crossing, never fills it)


def box_sum(a, r):
    c = np.cumsum(np.cumsum(np.pad(a, ((r + 1, r), (r + 1, r))), 0), 1)
    return c[2 * r + 1:, 2 * r + 1:] - c[:-2 * r - 1, 2 * r + 1:] - c[2 * r + 1:, :-2 * r - 1] + c[:-2 * r - 1, :-2 * r - 1]


def runs_to_segments(ink, horizontal):
    """Horizontal (or, transposed, vertical) runs of ink >= MIN_RUN, merged across adjacent rows."""
    a = ink if horizontal else ink.T
    segs = []  # [row0, row1, x0, x1, last_row, list of (row, x0, x1)]
    open_ = []
    for row in range(a.shape[0]):
        r = a[row]
        d = np.diff(np.concatenate(([0], r.view(np.int8), [0])))
        starts = np.flatnonzero(d == 1)
        ends = np.flatnonzero(d == -1)
        keep = (ends - starts) >= MIN_RUN
        runs = list(zip(starts[keep], ends[keep] - 1))
        new_open = []
        used = set()
        for s in open_:
            if s[4] < row - 2:
                segs.append(s)
                continue
            new_open.append(s)
        open_ = new_open
        for x0, x1 in runs:
            for i, s in enumerate(open_):
                if i in used:
                    continue
                # overlaps (or nearly touches) the segment's last run
                lx0, lx1 = s[5][-1][1], s[5][-1][2]
                # the same line continues: a run overlapping most of the last one and of similar
                # length (a letter's stroke against a wire is neither)
                if x0 <= lx1 + 3 and x1 >= lx0 - 3:
                    s[1] = row; s[2] = min(s[2], x0); s[3] = max(s[3], x1); s[4] = row
                    s[5].append((row, x0, x1))
                    used.add(i)
                    break
            else:
                open_.append([row, row, x0, x1, row, [(row, x0, x1)]])
                used.add(len(open_) - 1)
    segs += open_
    out = []
    for s in segs:
        rows = s[5]
        # a wire's runs are its longest; a symbol's edge or a letter merged in at one end adds
        # short runs over many rows, which are dropped
        top = max(rows, key=lambda r: r[2] - r[1])
        longest = top[2] - top[1] + 1
        # (a long line slopes across many rows; the chunking below follows it, so only a short
        # one is held to the rows near its longest run)
        rows = [r for r in rows if r[2] - r[1] + 1 >= min(0.4 * longest, 40) and (longest >= 120 or abs(r[0] - top[0]) <= 8)]
        x0, x1 = int(min(r[1] for r in rows)), int(max(r[2] for r in rows))
        # A photographed sheet bends long lines a little: a line is cut into pieces of at most
        # CHUNK px, each placed at its own height, and the pieces chain into one wire. Where the
        # line's own rows leave a gap (a symbol drawn across it, a stretch that is only lettering)
        # it is split there.
        n = max(1, int(np.ceil((x1 - x0 + 1) / CHUNK)))
        edges = np.linspace(x0, x1 + 1, n + 1).astype(int)
        stretch = []  # pieces of the current unbroken stretch
        stretches = []
        for a, b in zip(edges[:-1], edges[1:]):
            span = b - a
            cover = [(r[0], max(a, r[1]), min(b - 1, r[2])) for r in rows if r[2] >= a and r[1] < b]
            per_row = defaultdict(int)
            for y, c0, c1 in cover:
                per_row[y] += c1 - c0 + 1
            if not per_row:
                if stretch:
                    stretches.append(stretch); stretch = []
                continue
            best = max(per_row, key=per_row.get)
            near = [(y, c0, c1) for y, c0, c1 in cover if abs(y - best) <= 6]
            y = float(np.average([t[0] for t in near], weights=[t[2] - t[1] + 1 for t in near]))
            covered = np.zeros(span + 1, bool)
            for _, c0, c1 in near:
                covered[c0 - a:c1 - a + 1] = True
            # the covered stretches of this piece, bridging gaps of up to 6 px
            k = 0
            while k < span:
                if not covered[k]:
                    k += 1
                    continue
                e = k
                while e < span:
                    if covered[e]:
                        e += 1
                    elif covered[e:e + 7].any():
                        e += 1
                    else:
                        break
                if stretch and stretch[-1][2] < a + k - 1 - 6:
                    stretches.append(stretch); stretch = []
                if e - k >= 6:
                    stretch.append((a + k, y, a + e - 1))
                k = e
            if not covered[span - 1] and stretch:
                stretches.append(stretch); stretch = []
        if stretch:
            stretches.append(stretch)
        for st in stretches:
            if st[-1][2] - st[0][0] + 1 < MIN_RUN:
                continue
            gid = len(out)
            for a, y, b in st:
                out.append(((a, y, b, y) if horizontal else (y, a, y, b)) + (gid,))
    return out


def length(s):
    return abs(s[2] - s[0]) + abs(s[3] - s[1])


def build(pdf, cache):
    import fitz
    os.makedirs(cache, exist_ok=True)
    page = fitz.open(pdf)[0]
    # Ink contrast: how far below its local background a pixel is. As "g < bg - t" below, with g the
    # negated contrast and bg 0.
    pix = page.get_pixmap(matrix=fitz.Matrix(2, 2))
    c = np.frombuffer(pix.samples, np.uint8).reshape(pix.height, pix.width, pix.n)[:, :, :3].astype(np.int32)
    # The red channel: blue and dark ink darken it, the red-pen annotations don't (they would be
    # traced as wires otherwise).
    contrast = box_sum(c[:, :, 0], 20) / (41 * 41) - c[:, :, 0]
    # Parts photographed with a colour cast (listed in the drawing's manual.json as "colour_cast"
    # boxes) grey the ink out of the red channel: there, whichever channel darkens most.
    mpath = os.path.join(cache, "manual.json")
    for x0, y0, x1, y1 in (json.load(open(mpath)).get("colour_cast", []) if os.path.exists(mpath) else []):
        sub = c[y0:y1, x0:x1]
        best = np.zeros(sub.shape[:2])
        for k in range(3):
            best = np.maximum(best, box_sum(sub[:, :, k], 20) / (41 * 41) - sub[:, :, k])
        contrast[y0:y1, x0:x1] = best
    g = -contrast
    bg = np.zeros_like(g)
    ink = (g < bg - 28).astype(np.uint8)
    Image.fromarray(((1 - ink) * 255).astype(np.uint8)).save(os.path.join(cache, "ink.png"))
    # faint, thin stretches of a line break up: wires are found on a fainter threshold, closed by a
    # pixel each way along the line's direction
    faint = (g < bg - 16).astype(np.uint8)
    fh = faint.copy(); fh[:, 1:] |= faint[:, :-1]; fh[:, :-1] |= faint[:, 1:]
    fh[:, 2:] |= faint[:, :-2]; fh[:, :-2] |= faint[:, 2:]
    fv = faint.copy(); fv[1:, :] |= faint[:-1, :]; fv[:-1, :] |= faint[1:, :]
    fv[2:, :] |= faint[:-2, :]; fv[:-2, :] |= faint[2:, :]
    hs = runs_to_segments(fh, True)
    vs = runs_to_segments(fv, False)
    # a wire is drawn in solid ink: keep only segments mostly covered by dark ink (the photo-stitch
    # seams and pencil notes are faint)
    dark = (g < bg - DARK)
    dk = dark.copy()
    for dy in (-2, -1, 1, 2):
        dk |= np.roll(dark, dy, 0)
    for dx in (-2, -1, 1, 2):
        dk |= np.roll(dark, dx, 1)

    def solid(s):
        n = int(max(abs(s[2] - s[0]), abs(s[3] - s[1]))) + 1
        xs = np.linspace(s[0], s[2], n).round().astype(int).clip(0, dk.shape[1] - 1)
        ys = np.linspace(s[1], s[3], n).round().astype(int).clip(0, dk.shape[0] - 1)
        return dk[ys, xs].mean() >= SOLID
    hs = [s for s in hs if solid(s)]
    vs = [s for s in vs if solid(s)]
    fill = box_sum(ink.astype(np.int32), 3) / 49.0
    ys, xs = np.nonzero(fill >= DOT_FILL)
    # cluster dot pixels
    dots = []
    order = np.lexsort((xs, ys))
    for y, x in zip(ys[order], xs[order]):
        for d in dots:
            if abs(d[0] - x) <= 8 and abs(d[1] - y) <= 8:
                d[2] += 1
                break
        else:
            dots.append([int(x), int(y), 1])
    dots = [(x, y) for x, y, n in dots]
    json.dump({"h": [list(map(float, s)) for s in hs], "v": [list(map(float, s)) for s in vs], "dots": dots,
               "size": [pix.width, pix.height]}, open(os.path.join(cache, "segs.json"), "w"))
    print(len(hs), "horizontal,", len(vs), "vertical,", len(dots), "dots")


class Graph:
    def __init__(self, cache):
        d = json.load(open(os.path.join(cache, "segs.json")))
        self.h = d["h"]; self.v = d["v"]; self.dots = d["dots"]
        # a segment is (x0, y0, x1, y1); its fifth value, if any, is the line it is a piece of
        self.chain = [("h", s[4]) if len(s) > 4 else None for s in self.h] + [("v", s[4]) if len(s) > 4 else None for s in self.v]
        self.segs = [("h", s[:4]) for s in self.h] + [("v", s[:4]) for s in self.v]
        self.dot_arr = np.array(self.dots, float) if self.dots else np.zeros((0, 2))
        self.blockers = []  # symbol boxes a gap may not be bridged across (set by netlist.py)
        # a junction dot leaves short fragments of its own: they are the dot, not wires
        keep = [i for i, (k, s) in enumerate(self.segs)
                if length(s) >= 34 or not self.has_dot((s[0] + s[2]) / 2, (s[1] + s[3]) / 2, 14)]
        self.segs = [self.segs[i] for i in keep]
        self.chain = [self.chain[i] for i in keep]
        self.compute_real_ends()

    def compute_real_ends(self):
        """For each segment: whether its start and its end are a line's real ends (the first and
        last piece of a chained line), as opposed to joins between pieces."""
        first, last = {}, {}
        for i, c in enumerate(self.chain):
            if c is not None:
                first.setdefault(c, i); last[c] = i
        self.real_end = [((c is None or first[c] == i), (c is None or last[c] == i)) for i, c in enumerate(self.chain)]
        self.dot_arr = np.array(self.dots, float) if self.dots else np.zeros((0, 2))
        self._adj = None

    def has_dot(self, x, y, r=TOL + 3):
        if len(self.dot_arr) == 0:
            return False
        dd = np.abs(self.dot_arr - (x, y)).max(1)
        return bool((dd <= r).any())

    def adj(self):
        if self._adj is not None:
            return self._adj
        n = len(self.segs)
        adj = [set() for _ in range(n)]
        H = [(i, s) for i, (k, s) in enumerate(self.segs) if k == "h"]
        V = [(i, s) for i, (k, s) in enumerate(self.segs) if k == "v"]
        Vx = np.array([(s[0] + s[2]) / 2 for _, s in V]); Vy0 = np.array([min(s[1], s[3]) for _, s in V]); Vy1 = np.array([max(s[1], s[3]) for _, s in V])
        for i, (x0, y0, x1, y1) in H:
            cand = np.flatnonzero((Vx >= x0 - TOL) & (Vx <= x1 + TOL))
            for j in cand:
                vi, (vx0, vy0, vx1, vy1) = V[j]
                vx = Vx[j]
                hy = y0 + (y1 - y0) * ((vx - x0) / max(1, x1 - x0))
                if not (Vy0[j] - TOL <= hy <= Vy1[j] + TOL):
                    continue
                # only a line's real ends count, not the joins between the pieces of a long line
                h_end = (vx - x0 <= TOL + 2 and self.real_end[i][0]) or (x1 - vx <= TOL + 2 and self.real_end[i][1])
                v_end = ((hy - Vy0[j] <= TOL + 2 and self.real_end[vi][0]) or
                         (Vy1[j] - hy <= TOL + 2 and self.real_end[vi][1]))
                # a corner (both ends meet) connects; a T or a crossing only at a dot (the CAD's
                # convention; a wire ending on a gate's flat back is a T without one)
                # A T - one wire ending on another - joins as well, provided the ending wire doesn't
                # carry on beyond the other (then it's a crossing the scan broke into pieces).
                t_join = False
                if h_end != v_end:
                    if h_end:
                        side = 1 if vx - x0 <= TOL + 2 else -1  # the h wire lies on this side of vx
                        t_join = not self.covered("h", vx - side * 18, hy)
                    else:
                        side = 1 if hy - Vy0[j] <= TOL + 2 else -1
                        t_join = not self.covered("v", vx, hy - side * 18)
                # (scraps a few pixels long, left where wires cross, don't make corners)
                scrap = min(x1 - x0, Vy1[j] - Vy0[j]) < 24
                if (h_end and v_end and not scrap) or self.has_dot(vx, hy) or (t_join and not scrap):
                    adj[i].add(vi); adj[vi].add(i)
        # which ends of each segment meet a perpendicular one (turn a corner or join at a dot)
        turned = [[False, False] for _ in range(n)]
        for i in range(n):
            k, s = self.segs[i]
            for j in adj[i]:
                kj, t = self.segs[j]
                if kj == k:
                    continue
                for e, (ex, ey) in enumerate(((s[0], s[1]), (s[2], s[3]))):
                    if kj == "v" and abs(ex - (t[0] + t[2]) / 2) <= TOL + 3:
                        turned[i][e] = True
                    if kj == "h" and abs(ey - (t[1] + t[3]) / 2) <= TOL + 3:
                        turned[i][e] = True
        # the pieces of one line
        by_chain = defaultdict(list)
        for i, c in enumerate(self.chain):
            if c is not None:
                by_chain[c].append(i)
        for members in by_chain.values():
            for a, b in zip(members, members[1:]):
                adj[a].add(b); adj[b].add(a)
        # collinear continuations (seams, breaks): a segment's end near the next one's start along
        # the same line, found through a grid of end points
        GAP, OFF, OVERLAP, JOG = 70, 4, 200, 0  # (jogs: off, they bridged bus lines)
        for kind, group in (("h", H), ("v", V)):
            starts = defaultdict(list)
            for i, s in group:
                sx, sy = (s[0], s[1]) if kind == "h" else (s[1], s[0])  # along, across
                tx = s[2] if kind == "h" else s[3]
                starts[(int(sx) // GAP, int(sy) // 8)].append((sx, sy, tx, i))
            for i, s in group:
                ex, ey = (s[2], s[3]) if kind == "h" else (s[3], s[2])
                for bx in range((int(ex) - OVERLAP) // GAP, int(ex) // GAP + 2):
                    for by in range(int(ey) // 8 - 3, int(ey) // 8 + 4):
                        for sx, sy, tx, j in starts.get((bx, by), ()):
                            if j == i or tx <= ex:
                                continue
                            if OFF < abs(sy - ey) <= JOG:
                                # a jog: the line steps sideways by a stroke too short to be found
                                if abs(sx - ex) <= 8 and not turned[i][1] and not turned[j][0]:
                                    adj[i].add(j); adj[j].add(i)
                                continue
                            if abs(sy - ey) > OFF:
                                continue
                            # the next piece just after this one, or overlapping it (one wire split
                            # in two where the scan shifted it; both long enough to be wire)
                            # A gap is bridged only between two free ends: where a wire turns a
                            # corner it ends there, and a wire on the same line beyond is another net.
                            gap_ok = 0 <= sx - ex <= GAP and not turned[i][1] and not turned[j][0]
                            if gap_ok and sx - ex > 8:
                                mx, my = ((ex + sx) / 2, ey) if kind == "h" else (ey, (ex + sx) / 2)
                                if any(b[0] - 4 <= mx <= b[2] + 4 and b[1] - 4 <= my <= b[3] + 4 for b in self.blockers):
                                    gap_ok = False  # (a gap across a symbol is the symbol, not a break)
                            if gap_ok or (sx - ex < 0 and min(ex - sx, tx - sx) >= 40 and length(s) >= 40):
                                adj[i].add(j); adj[j].add(i)
        # Doubled lines: the same wire found twice a few pixels apart (a thick or slanted stroke)
        for kind in ("h", "v"):
            rows = defaultdict(list)
            for i, (k, sg) in enumerate(self.segs):
                if k != kind:
                    continue
                c = (sg[1] + sg[3]) / 2 if kind == "h" else (sg[0] + sg[2]) / 2
                lo, hi = (min(sg[0], sg[2]), max(sg[0], sg[2])) if kind == "h" else (min(sg[1], sg[3]), max(sg[1], sg[3]))
                rows[int(c) // 4].append((c, lo, hi, i))
            for b, items in rows.items():
                for c, lo, hi, i in items:
                    for bb in (b - 1, b, b + 1):
                        for c2, lo2, hi2, j in rows.get(bb, ()):
                            ov = min(hi, hi2) - max(lo, lo2)
                            if j > i and abs(c2 - c) <= 4.5 and ov >= 10 and ov >= 0.5 * min(hi - lo, hi2 - lo2):
                                adj[i].add(j); adj[j].add(i)
        self.seam_joins(adj, turned)
        self._adj = adj
        return adj

    def seam_joins(self, adj, turned):
        """Join long lines broken at a photo-stitch seam, where the two photographs are offset by up
        to a bus spacing: the free ends and free starts facing each other across a short gap are
        paired in order, using the offset most of them agree on."""
        for kind in ("h", "v"):
            idx = {}
            for i, (k, s) in enumerate(self.segs):
                if k != kind or self.chain[i] is None:
                    continue
                idx.setdefault(self.chain[i], []).append(i)
            lines = []
            for c, members in idx.items():
                first, last = members[0], members[-1]
                a, b = self.segs[first][1], self.segs[last][1]
                if kind == "h":
                    x0, y0, x1, y1 = a[0], a[1], b[2], b[3]
                else:
                    x0, y0, x1, y1 = a[1], a[0], b[3], b[2]
                if x1 - x0 < 250:
                    continue
                lines.append((x0, y0, x1, y1, first, last))
            ends = [(x1, y1, last) for x0, y0, x1, y1, first, last in lines if not turned[last][1]]
            starts = [(x0, y0, first) for x0, y0, x1, y1, first, last in lines if not turned[first][0]]
            for ex, ey, i in ends:
                cand = [(sx, sy, j) for sx, sy, j in starts if 0 < sx - ex <= 120 and abs(sy - ey) <= 35]
                if not cand:
                    continue
                # the local offset: what the neighbouring breaks across the same gap agree on
                near_ends = [(x, y) for x, y, _ in ends if abs(x - ex) <= 60 and abs(y - ey) <= 300]
                near_starts = [(x, y) for x, y, _ in starts if abs(x - ex) <= 180 and abs(y - ey) <= 330]
                offs = []
                for x, y in near_ends:
                    d = [sy2 - y for sx2, sy2 in near_starts if 0 < sx2 - x <= 120 and abs(sy2 - y) <= 35]
                    if len(d) == 1:
                        offs.append(d[0])
                # a seam breaks several lines at once: without three neighbours agreeing, it is
                # not one, and the ends are different wires
                if len(offs) < 3 or np.ptp(offs) > 8:
                    continue
                off = float(np.median(offs))
                best = min(cand, key=lambda c: abs(c[1] - ey - off))
                if abs(best[1] - ey - off) <= 8:
                    adj[i].add(best[2]); adj[best[2]].add(i)

    def covered(self, kind, x, y):
        """Is there a segment of this kind through (x, y)?"""
        if not hasattr(self, "_cover"):
            self._cover = {"h": defaultdict(list), "v": defaultdict(list)}
            for i, (k, s) in enumerate(self.segs):
                if k == "h":
                    self._cover["h"][int((s[1] + s[3]) / 2) // 8].append(s)
                else:
                    self._cover["v"][int((s[0] + s[2]) / 2) // 8].append(s)
        if kind == "h":
            for b in (int(y) // 8 - 1, int(y) // 8, int(y) // 8 + 1):
                for s in self._cover["h"][b]:
                    if abs((s[1] + s[3]) / 2 - y) <= 4 and min(s[0], s[2]) - 2 <= x <= max(s[0], s[2]) + 2:
                        return True
        else:
            for b in (int(x) // 8 - 1, int(x) // 8, int(x) // 8 + 1):
                for s in self._cover["v"][b]:
                    if abs((s[0] + s[2]) / 2 - x) <= 4 and min(s[1], s[3]) - 2 <= y <= max(s[1], s[3]) + 2:
                        return True
        return False

    def nearest(self, x, y):
        best, bi = 1e9, -1
        for i, (k, s) in enumerate(self.segs):
            x0, y0, x1, y1 = s
            if k == "h":
                if x0 - 3 <= x <= x1 + 3:
                    d = abs(y - (y0 + (y1 - y0) * (x - x0) / max(1, x1 - x0)))
                else:
                    continue
            else:
                if min(y0, y1) - 3 <= y <= max(y0, y1) + 3:
                    d = abs(x - (x0 + x1) / 2)
                else:
                    continue
            if d < best:
                best, bi = d, i
        return bi if best <= 10 else -1

    def net(self, x, y):
        start = self.nearest(x, y)
        if start < 0:
            return []
        adj = self.adj()
        seen, todo = {start}, [start]
        while todo:
            i = todo.pop()
            for j in adj[i]:
                if j not in seen:
                    seen.add(j); todo.append(j)
        return sorted(seen)

    def ends(self, net):
        """A net's free line ends (touching no other part of it): its pins and labels, each with the
        far end of its segment, giving the direction the wire leaves in."""
        adj = self.adj()
        out = []
        for i in net:
            k, (x0, y0, x1, y1) = self.segs[i]
            for n, (ex, ey) in enumerate(((x0, y0), (x1, y1))):
                if not self.real_end[i][n]:
                    continue
                e_al = ex if k == "h" else ey  # along the line
                outward = -1 if n == 0 else 1
                touched = False
                for j in adj[i]:
                    kj, (a0, b0, a1, b1) = self.segs[j]
                    if kj != k:
                        # a perpendicular wire at this end
                        if kj == "v" and abs(ex - (a0 + a1) / 2) <= TOL + 3 and min(b0, b1) - TOL <= ey <= max(b0, b1) + TOL:
                            touched = True
                        if kj == "h" and abs(ey - (b0 + b1) / 2) <= TOL + 3 and min(a0, a1) - TOL <= ex <= max(a0, a1) + TOL:
                            touched = True
                    else:
                        # the same line carrying on past this end
                        lo, hi = (min(a0, a1), max(a0, a1)) if k == "h" else (min(b0, b1), max(b0, b1))
                        if lo <= e_al + outward * 10 <= hi or (lo > e_al if outward > 0 else hi < e_al):
                            touched = True
                if not touched:
                    ox, oy = (x1, y1) if n == 0 else (x0, y0)
                    out.append((int(ex), int(ey), int(ox), int(oy)))
        return out


def main():
    cmd = sys.argv[1]
    if cmd == "build":
        build(sys.argv[2], sys.argv[3])
        return
    g = Graph(sys.argv[2])
    if cmd == "trace":
        for p in sys.argv[3:]:
            x, y = map(int, p.split(","))
            net = g.net(x, y)
            print(f"net at {x},{y}: {len(net)} segments; ends:", g.ends(net))
    elif cmd == "grid":
        # a crop with a labelled 100 px grid, to read coordinates from
        out = sys.argv[3]
        x0, y0, x1, y1 = map(int, sys.argv[4].split(","))
        im = Image.open(os.path.join(sys.argv[2], "ink.png")).convert("RGB").crop((x0, y0, x1, y1))
        dr = ImageDraw.Draw(im)
        for gx in range((x0 // 100 + 1) * 100, x1, 100):
            dr.line([(gx - x0, 0), (gx - x0, y1 - y0)], fill=(120, 200, 255) if gx % 500 else (0, 120, 255), width=1)
            dr.text((gx - x0 + 2, 2), str(gx), fill=(0, 90, 220))
        for gy in range((y0 // 100 + 1) * 100, y1, 100):
            dr.line([(0, gy - y0), (x1 - x0, gy - y0)], fill=(120, 200, 255) if gy % 500 else (0, 120, 255), width=1)
            dr.text((2, gy - y0 + 2), str(gy), fill=(0, 90, 220))
        im.save(out, quality=90)
    elif cmd == "show":
        out = sys.argv[3]
        x0, y0, x1, y1 = map(int, sys.argv[4].split(","))
        im = Image.open(os.path.join(sys.argv[2], "ink.png")).convert("RGB").crop((x0, y0, x1, y1))
        dr = ImageDraw.Draw(im)
        colours = [(230, 0, 0), (0, 150, 0), (0, 0, 230), (200, 0, 200), (0, 160, 160), (200, 120, 0)]
        for n, p in enumerate(sys.argv[5:]):
            x, y = map(int, p.split(","))
            c = colours[n % len(colours)]
            net = g.net(x, y)
            for i in net:
                k, (a0, b0, a1, b1) = g.segs[i]
                dr.line([(a0 - x0, b0 - y0), (a1 - x0, b1 - y0)], fill=c, width=5)
            for ex, ey, *_ in g.ends(net):
                dr.ellipse([ex - x0 - 9, ey - y0 - 9, ex - x0 + 9, ey - y0 + 9], outline=c, width=3)
        for dx, dy in g.dots:
            if x0 <= dx < x1 and y0 <= dy < y1:
                dr.rectangle([dx - x0 - 3, dy - y0 - 3, dx - x0 + 3, dy - y0 + 3], outline=(255, 140, 0))
        im.save(out, quality=88)


if __name__ == "__main__":
    main()
