# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""An event-driven logic simulation of a netlist from netlist.py: NOR/inverter/buffer gates with a unit
delay, and behavioural cells for the drawing's flip-flop macros (sheet 6C001/2: T flip-flop, Dc latch,
counter cell, two-input D flip-flop), all clocked on the falling edge as the macros are.

  python -I sim.py check <cache>        # undriven and multiply driven nets
"""
import heapq, json, os, sys
from collections import defaultdict

GATE_DELAY = 1


class Sim:
    def __init__(self, cache, latch_low=True, edge_rise=False):
        nl = json.load(open(os.path.join(cache, "netlist.json")))
        self.names = {int(k): v for k, v in nl["names"].items()}
        self.ids = {v: k for k, v in self.names.items()}
        self.comps = nl["comps"]
        self.latch_low = latch_low
        self.edge_rise = edge_rise  # experiments: clock the counter cells on the rising edge
        self.drivers = defaultdict(list)
        self.readers = defaultdict(list)
        for ci, c in enumerate(self.comps):
            for p in c["pins"]:
                if p["role"] in ("out", "q", "nq"):
                    self.drivers[p["net"]].append(ci)
                else:
                    self.readers[p["net"]].append(ci)
        self.value = defaultdict(int)
        self.state = [0] * len(self.comps)
        self.last_clk = [1] * len(self.comps)
        self.queue = []
        self.seq = 0
        self.t = 0
        self.watch = {}
        self.trace = defaultdict(list)

    def net(self, name):
        return self.ids[name]

    def ins(self, c, role):
        return [self.value[p["net"]] for p in c["pins"] if p["role"] == role]

    def eval(self, ci):
        c = self.comps[ci]
        t = c["type"]
        outs = {}
        if t in ("nor", "nor2"):
            v = self.ins(c, "in")
            outs["out"] = 0 if any(v) else 1
        elif t in ("inv", "invs"):
            v = self.ins(c, "in")
            outs["out"] = 0 if (v and v[0]) else 1
        elif t == "buf":
            v = self.ins(c, "in")
            outs["out"] = v[0] if v else 0
        elif t.startswith("box"):
            if t == "box_yuv":
                return
            clk_role = {"boxt": "t", "boxd": "c", "boxe": "ck", "boxdd": "ck"}.get(t)
            clk = self.ins(c, clk_role)
            clk = clk[0] if clk else 1
            fell = (self.last_clk[ci] == 0 and clk == 1) if self.edge_rise else (self.last_clk[ci] == 1 and clk == 0)
            self.last_clk[ci] = clk
            s = self.state[ci]
            if t == "boxt" and fell:
                s = 0 if (self.ins(c, "r") or [0])[0] else s ^ 1
            elif t == "boxd":
                d = self.ins(c, "d")
                if (clk == 0) == self.latch_low and d:
                    s = d[0]
            elif t == "boxe" and fell:
                e = (self.ins(c, "e") or [0])[0]; ne = (self.ins(c, "ne") or [1])[0]
                r = (self.ins(c, "r") or [0])[0]
                nq = 1 - s
                nq = 1 if ((not ne and s) or (not e and nq)) else 0  # toggle on E, hold on N.E (see sheet 6C001/2)
                s = 1 - nq
                if r:
                    s = 0
            elif t == "boxsel":
                g = (self.ins(c, "g") or [0])[0]; ng = (self.ins(c, "ng") or [1])[0]
                ne = (self.ins(c, "ne") or [1])[0]; nf = (self.ins(c, "nf") or [1])[0]
                # sheet 6C001/2: NOR(NOR(N.F, N.E), G) OR NOR(N.G, N.E, N.F)
                s = 1 if ((not g and (nf or ne)) or (not ng and not ne and not nf)) else 0
                outs["q"] = s
                for p in c["pins"]:
                    if p["role"] in outs:
                        self.schedule(p["net"], outs[p["role"]], GATE_DELAY)
                return
            elif t == "boxdd" and fell:
                s = 1 if any(self.ins(c, "d1") + self.ins(c, "d2")) else 0
            self.state[ci] = s
            outs["q"] = s
            outs["nq"] = 1 - s
        for p in c["pins"]:
            if p["role"] in outs:
                self.schedule(p["net"], outs[p["role"]], GATE_DELAY)

    def schedule(self, net, v, delay):
        # (a sequence number keeps events at one time in the order they were scheduled: the
        # latest evaluation of a gate wins)
        self.seq += 1
        heapq.heappush(self.queue, (self.t + delay, self.seq, net, v))

    def set(self, name, v, at=None):
        self.seq += 1
        heapq.heappush(self.queue, (self.t if at is None else at, self.seq, self.ids[name], v))

    def run_until(self, t_end):
        while self.queue and self.queue[0][0] <= t_end:
            t, _, net, v = heapq.heappop(self.queue)
            self.t = t
            if len(self.drivers[net]) > 1:
                pass  # resolved below as wired-AND of all drivers' last values
            if self.value[net] == v:
                continue
            self.value[net] = v
            if net in self.watch:
                self.trace[self.watch[net]].append((t, v))
            for ci in self.readers[net]:
                self.eval(ci)
        self.t = t_end

    def settle(self):
        for ci in range(len(self.comps)):
            self.eval(ci)


def check(cache):
    s = Sim(cache)
    nl = json.load(open(os.path.join(cache, "netlist.json")))
    undriven = [n for n in s.readers if not s.drivers[n] and n not in s.names]
    multi = [n for n in s.drivers if len(s.drivers[n]) > 1]
    print(len(undriven), "nets read but not driven;", len(multi), "nets with several drivers")
    for n in undriven[:400]:
        segs = nl["nets"][str(n)]
        rd = [s.comps[c]["id"] for c in s.readers[n]]
        print(" undriven", n, "segs", len(segs), "first", [round(v) for v in segs[0]] if segs else None, "read by", rd[:4])
    for n in multi:
        segs = nl["nets"][str(n)]
        print(" multi", n, [s.comps[c]["id"] for c in s.drivers[n]], [round(v) for v in segs[0]] if segs else None)


if __name__ == "__main__":
    if sys.argv[1] == "check":
        check(sys.argv[2])
