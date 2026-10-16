# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A Z80 bus model driving the 6C001 netlist: NOPs fetched from &8000 (uncontended), each M1's
refresh putting I=&40 (or &00) on the bus with /MREQ, clocked by the ULA's own CPU clock pin.
Prints a timeline (one character per oscillator half-cycle) of the CPU clock, /MREQ, A14 and the
ULA's /RAS and /CAS in the display area, with each T4 marked.
  python -I snowsim.py <cache> <I: 64|0> <start T> <length T> [skew half-cycles]"""
import sys
sys.path.insert(0, '.')
import sim
cache, ireg, start, length = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])
extra = int(sys.argv[5]) if len(sys.argv) > 5 else 0  # internal T-states after each M1 (instruction length 4+extra)
skew = 0
HALF = 12   # oscillator half-cycle (35.7 ns) in gate delays (~3 ns each, sheet 063)
D_ADDR, D_MREQ = 37, 28   # Z80 output delays after the clock edge: 110 ns, 85 ns
s = sim.Sim(cache)
for k, v in {"N.MREQ": 1, "N.IORQ": 1, "N.RD": 1, "N.WR": 1, "A14": 0, "A15": 1}.items():
    s.set(k, v, 0)
s.settle()
cpu = s.ids["N.CPU"]
for nm in ("N.RAS", "N.CAS", "N.CPU", "N.MREQ", "A14"):
    s.watch[s.ids[nm]] = nm
s.watch[380] = "AEN"   # the address pins' enable (low: the ULA drives A0-A6)
tstate = 0          # T-state within the M1 (1..4), advanced on each CPU clock rise
last = s.value[cpu]
marks = []          # (half-cycle index, char) for T4 starts
h = 0
c0 = int(start * 4)
running = False
for c in range(c0 + int(length * 4) + 8):
    for half in (0, 1):
        t = (c * 2 + half) * HALF
        s.set('OSC', 1 - half, t)
        s.run_until(t + HALF - 1)
        if c < c0 - 4 * skew:
            continue
        v = s.value[cpu]
        if v != last:
            now = s.t
            if v == 1:   # rising edge: next T-state
                tstate = tstate % (4 + extra) + 1
                if tstate == 1:
                    s.set("A15", 1, now + D_ADDR); s.set("A14", 0, now + D_ADDR)        # PC = &8000
                elif tstate == 3:
                    s.set("N.MREQ", 1, now + D_MREQ); s.set("N.RD", 1, now + D_MREQ)
                    s.set("A15", 0, now + D_ADDR); s.set("A14", 1 if ireg & 0x40 else 0, now + D_ADDR)  # IR on the bus
                elif tstate == 4:
                    marks.append((c * 2 + half, '4'))
            else:        # falling edge
                if tstate == 1:
                    s.set("N.MREQ", 0, now + D_MREQ); s.set("N.RD", 0, now + D_MREQ)
                elif tstate == 3:
                    s.set("N.MREQ", 0, now + D_MREQ)                            # refresh MREQ
                elif tstate == 4:
                    s.set("N.MREQ", 1, now + D_MREQ)
            last = v
lo = c0 * 2
n = int(length * 8)
for nm in ("N.CPU", "N.MREQ", "A14", "N.RAS", "N.CAS", "AEN"):
    tr = s.trace.get(nm, [])
    line, v, i = [], 1, 0
    for k in range(n):
        tt = (lo + k) * HALF + HALF // 2
        while i < len(tr) and tr[i][0] <= tt:
            v = tr[i][1]; i += 1
        line.append('#' if v else '.')
    print(f"{nm:6}", ''.join(line))
mk = [' '] * n
for hc, ch in marks:
    if 0 <= hc - lo < n:
        mk[hc - lo] = ch
print("T4    ", ''.join(mk))
