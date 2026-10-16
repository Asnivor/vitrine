# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Runs the 6C001 netlist into the display area, then (optionally) holds a contended address
(A14=1, A15=0) with /MREQ high, and prints N.CPU, N.RAS and N.CAS over a stretch as a timeline of
oscillator half-cycles (14 MHz), one character per half-cycle: '#' high, '.' low.
  python -I contend.py <cache> <contended 0|1> <start T> <length T>"""
import sys
sys.path.insert(0, '.')
import sim
cache, cont, start, length = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])
HALF = 40
s = sim.Sim(cache)
for k, v in {"N.MREQ": 1, "N.IORQ": 1, "N.RD": 1, "N.WR": 1, "A14": 0, "A15": 0}.items():
    s.set(k, v, 0)
s.settle()
names = ["N.CPU", "N.RAS", "N.CAS", "N.INT"]
for nm in names:
    s.watch[s.ids[nm]] = nm
c0 = int(start * 4)
for c in range(c0 + int(length * 4) + 8):
    if c == c0 and cont:
        s.set("A14", 1, c * 2 * HALF)
    s.set('OSC', 1, c * 2 * HALF); s.set('OSC', 0, c * 2 * HALF + HALF); s.run_until(c * 2 * HALF + 2 * HALF - 1)
for nm in names:
    tr = s.trace.get(nm, [])
    line = []
    v = 1
    i = 0
    for h in range(int(length * 8)):
        t = (c0 * 2 + h) * HALF + HALF // 2
        while i < len(tr) and tr[i][0] <= t:
            v = tr[i][1]; i += 1
        line.append('#' if v else '.')
    print(f"{nm:6}", ''.join(line))
