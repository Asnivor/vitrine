# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Runs the 6C001 netlist for N oscillator cycles (bus idle) and reports, in T-states (4 osc cycles),
the period and width of N.INT and the line rate (watching a counter bit)."""
import sys, time
sys.path.insert(0, '.')
import sim
s = sim.Sim(sys.argv[1]); N = int(sys.argv[2])
for k, v in {"N.MREQ": 1, "N.IORQ": 1, "N.RD": 1, "N.WR": 1, "A14": 0, "A15": 0}.items():
    s.set(k, v, 0)
s.settle()
for nm in ("N.INT", "N.CPU"):
    s.watch[s.ids[nm]] = nm
s.watch[270] = "Hclk"
t0 = time.time()
for c in range(N):
    s.set('OSC', 1, c * 80); s.set('OSC', 0, c * 80 + 40); s.run_until(c * 80 + 79)
print(f"{N} osc cycles in {time.time() - t0:.0f}s")
T = lambda t: t / 80 / 4
tr = s.trace["N.INT"]
lows = [(T(a), T(b)) for (a, va), (b, vb) in zip(tr, tr[1:]) if va == 0 and vb == 1 and T(b) - T(a) > 2]
print("N.INT low pulses (start T, width T):", [(round(a, 2), round(b - a, 2)) for a, b in lows])
print("periods:", [round(b[0] - a[0], 2) for a, b in zip(lows, lows[1:])])
h = [t for t, v in s.trace["Hclk"] if v == 0]
print("H clock periods (T):", sorted({round(T(b - a)) for a, b in zip(h, h[1:])}))
