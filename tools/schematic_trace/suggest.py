# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""For each undriven net, the nearest wire of another net that its free ends point at (same line,
within 90 px, or a perpendicular wire it stops just short of): candidate joins to check by eye."""
import json, sys
sys.path.insert(0, '.')
import sim
cache = sys.argv[1]
s = sim.Sim(cache)
nl = json.load(open(cache + '/netlist.json'))
segs_of = {int(n): v for n, v in nl['nets'].items()}
und = [n for n in s.readers if not s.drivers[n] and n not in s.names]
def ends(segs):
    pts = []
    for a, b, c, d in segs:
        pts += [((a, b), (c, d)), ((c, d), (a, b))]
    return pts
for n in und:
    best = None
    for (ex, ey), (ox, oy) in ends(segs_of[n]):
        dx, dy = ex - ox, ey - oy
        L = max(abs(dx), abs(dy)) or 1
        ux, uy = dx / L, dy / L  # direction the wire is heading at this end
        for m, segs in segs_of.items():
            if m == n:
                continue
            for a, b, c, d in segs:
                # distance ahead along the heading to this segment
                for t in range(4, 91, 3):
                    px, py = ex + ux * t, ey + uy * t
                    if min(a, c) - 3 <= px <= max(a, c) + 3 and min(b, d) - 3 <= py <= max(b, d) + 3:
                        if best is None or t < best[0]:
                            best = (t, m, (round(ex), round(ey)), (round(px), round(py)))
                        break
    if best:
        t, m, e, p = best
        print(f"{n:5} -> {m:5} gap {t:3}  end {e} meets {p}  drivers of {m}: {[s.comps[c]['id'] for c in s.drivers[m]]}")
