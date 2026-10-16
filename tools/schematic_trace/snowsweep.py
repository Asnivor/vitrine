# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sweeps instruction lengths (4..11 T) of a Z80 bus model (snowsim's) over one display line with
I=&40, and classifies every fetch group: where the refresh's T4 fell (T-states after the group's
first /RAS fall, as the ULA would fetch with no refresh), and what /RAS did:
  ok      - two separate /RAS pulses, each after the ULA enabled its address
  row-R   - /RAS fell before the ULA drove its row address (the DRAM latched the refresh row)
  merged  - /RAS stayed low between the two pairs (pair 2 read with pair 1's row)"""
import sys
sys.path.insert(0, '.')
import sim
cache = sys.argv[1]
HALF = 40
D_ADDR, D_MREQ = 110, 80   # Z80 output delays after the clock edge, in gate units (~0.9 ns each)
START, LENGTH = 25255, 224
# the reference: group /RAS falls with no CPU activity
def run(ireg, extra, idle=False):
    s = sim.Sim(cache)
    for k, v in {"N.MREQ": 1, "N.IORQ": 1, "N.RD": 1, "N.WR": 1, "A14": 0, "A15": 1}.items():
        s.set(k, v, 0)
    s.settle()
    cpu = s.ids["N.CPU"]
    s.watch[s.ids["N.RAS"]] = "RAS"; s.watch[380] = "AEN"; s.watch[cpu] = "CPU"
    tstate, last, t4s = 0, s.value[cpu], []
    c0 = int(START * 4)
    for c in range(c0 + LENGTH * 4):
        for half in (0, 1):
            t = (c * 2 + half) * HALF
            s.set('OSC', 1 - half, t); s.run_until(t + HALF - 1)
            if idle or c < c0 - 64:
                continue
            v = s.value[cpu]
            if v != last:
                now = s.t
                # an instruction: M1 (T1-T4), then `extra` 3-T memory reads from &8000
                if v == 1:
                    tstate = tstate % (4 + 3 * extra) + 1
                    if tstate == 1:
                        s.set("A15", 1, now + D_ADDR); s.set("A14", 0, now + D_ADDR)
                    elif tstate == 3:
                        s.set("N.MREQ", 1, now + D_MREQ); s.set("N.RD", 1, now + D_MREQ)
                        s.set("A15", 0, now + D_ADDR); s.set("A14", 1 if ireg & 0x40 else 0, now + D_ADDR)
                    elif tstate == 4:
                        t4s.append(now)
                    elif tstate > 4 and (tstate - 5) % 3 == 0:   # a read's T1: its address
                        s.set("A15", 1, now + D_ADDR); s.set("A14", 0, now + D_ADDR)
                else:
                    if tstate == 1:
                        s.set("N.MREQ", 0, now + D_MREQ); s.set("N.RD", 0, now + D_MREQ)
                    elif tstate == 3:
                        s.set("N.MREQ", 0, now + D_MREQ)
                    elif tstate == 4:
                        s.set("N.MREQ", 1, now + D_MREQ)
                    elif tstate > 4 and (tstate - 5) % 3 == 0:   # read T1 falling: MREQ, RD
                        s.set("N.MREQ", 0, now + D_MREQ); s.set("N.RD", 0, now + D_MREQ)
                    elif tstate > 4 and (tstate - 5) % 3 == 2:   # read T3 falling: end
                        s.set("N.MREQ", 1, now + D_MREQ); s.set("N.RD", 1, now + D_MREQ)
                last = v
    return s.trace.get("RAS", []), s.trace.get("AEN", []), t4s
ref, _, _ = run(64, 0, idle=True)
falls = [t for t, v in ref if v == 0 and t > START * 320]
# first /RAS of each group: a fall at least 3 T after the one before (glitches and the second pair
# are closer)
groups = [t for k, t in enumerate(falls) if k == 0 or t - falls[k - 1] >= 3 * 320]
from collections import defaultdict
seen = {}
def wave(tr, a, b):
    out, v = [], 1
    j = 0
    for k in range(int((b - a) / 40)):
        t = a + k * 40 + 20
        while j < len(tr) and tr[j][0] <= t:
            v = tr[j][1]; j += 1
        out.append('#' if v else '.')
    return ''.join(out)
for extra in (0, 1, 2, 3):
    ras, aen, t4s = run(64, extra)
    for g in groups:
        a, b = g - 320, g + 4 * 320
        refs = tuple(round((t - g) / 320 * 8) for t in t4s if a - 160 <= t <= b + 160)   # T4 starts, in 1/8 T
        if not refs or refs in seen:
            continue
        seen[refs] = (wave(ras, a, b), wave(aen, a, b))
ref_wave = wave(ref, groups[3] - 320, groups[3] + 4 * 320)
print("time (1/8 T from 1 T before the first video /RAS)")
print("idle     RAS", ref_wave)
for refs in sorted(seen):
    r, e = seen[refs]
    mreq = ['#'] * len(r)
    for q in refs:
        for k in range(q - 4 + 8, q + 4 + 8):   # refresh /MREQ low from T4-0.5 to T4+0.5 (index offset 8 = 1 T)
            if 0 <= k < len(mreq): mreq[k] = '.'
    print(f"T4 {str([x/8 for x in refs]):18}")
    print("  rMREQ   ", ''.join(mreq))
    print("  RAS     ", r)
    print("  AEN     ", e)
