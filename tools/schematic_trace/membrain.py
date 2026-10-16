# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Replays a Membrain tester program (the language of Ferranti's 1983 production test listings for
the 6C001) against a netlist from netlist.py, and reports every compare that disagrees.

  python -I membrain.py <cache> <program.mb> [--trace] [--show] [--max-fail N] [--video]
      [--inertial] [--cycle R,F,S] [--invs N] [--probe net,net] [--save T file | --load file --from T]
  best fit so far: --inertial --cycle 40,80,52 --invs 12 (see the README for every option)

The language, as decoded from the 6C001 listings (docs/ferranti-ula.md, section 3.11):
  \\...\\          a comment
  T(n)            a step label; B(n) a fail bin; #(n), KNA.., KNE.. tester setup (ignored here)
  H<list> L<list> drive a pin the tester drives high/low, or set the level it expects on one it reads
  I<list> O<list> the tester drives these pins (I: the chip's inputs) / reads them (O: its outputs)
  M<list> N<list> include these pins in the compare / leave them out; N* empties the compare set
  L* I*           every pin low / every pin driven by the tester
  C(n)+42         n positive pulses on channel 42 (the buffer card's oscillator into pin 39)
  C(n)-p          n negative pulses on pin p
  D(n)            a strobe delay (here: let the logic settle)
  X               compare every included pin
  GP(n)           compare, and if every included pin agrees, continue at T(n)
  R(n)[...]       repeat
  E               end
  <list>          pins and ranges: 2/3,20,23/24
Channel 41 sets the buffer card's pull on pins the chip leaves floating (/RAS and A0-A6 are
tristate): low pulls up, high pulls down. Channels 43 and up are analogue comparators on the
buffer card (video levels, sync, tape), which this logic-level model does not have; compares on
them are counted but skipped.
"""
import pickle
import re
import sys

sys.path.insert(0, '.')
import sim

HALF = 40      # oscillator half-cycle, in gate delays
SETTLE = 60    # gate delays allowed for the logic to settle before a compare
GATE = 2       # gate delay with --inertial (a pulse this short or shorter is swallowed)
INVS_DELAY = 0 # the drawing's small 'invs' inverters are delay elements: their delay, if set
VIDEO = False      # compare channels 45 and 58 through the approximated video comparators
OSC_INVERT = 0     # experiment: the oscillator cell inverts the pin
HOLD_HIGH = False  # experiment: the oscillator stays high between bursts
CYCLE = None   # (rise, fall, strobe) within a tester cycle, in gate delays; strobe None = settled
STROBE = None  # if set: compare this many gate delays after the last clock edge, settled or not

PINS = {1: "N.CAS", 2: "N.WR", 3: "N.RD", 4: "N.DRAMWE", 5: "A0", 12: "N.INT", 18: "D0", 19: "KB0",
        20: "KB1", 21: "D1", 22: "D2", 23: "KB2", 24: "KB3", 25: "D3", 26: "KB4", 27: "D4", 29: "D5",
        30: "D6", 31: "D7", 32: "N.CPU", 33: "N.IORQ", 34: "N.ROMCS", 35: "N.RAS", 36: "A14", 37: "A15",
        38: "N.MREQ", 39: "OSC"}
# A1-A6 have no name on the drawing's nets; these are the outputs of their R36 tristate drivers
ADDR_DRIVERS = {6: "buf173", 7: "buf172", 8: "buf176", 9: "buf175", 10: "buf174", 11: "buf171"}


class Jump(Exception):
    def __init__(self, label):
        self.label = label


def parse(text):
    text = re.sub(r"\\[^\\]*\\", " ", text)
    tok = re.compile(r"\s+|,|T\((\d+)\)|B\((\d+)\)|#\(\d+\)|GP\((\d+)\)|C\((\d+)\)([+-])(\d+)|D\((\d+)\)"
                     r"|R\((\d+)\)\[|\]|KN[AE]|([HLMNIO])\*|([HLMNIOXE])|(\d+)(?:/(\d+))?")
    root = []
    stack = [root]
    cmd = None
    pos = 0
    while pos < len(text):
        m = tok.match(text, pos)
        if not m:
            raise SyntaxError(f"at {pos}: {text[pos:pos + 30]!r}")
        pos = m.end()
        s = m.group(0)
        out = stack[-1]
        if not s.strip() or s == ",":
            continue
        if m.group(1):
            out.append(("label", int(m.group(1))))
        elif m.group(2) or s.startswith("#"):
            cmd = None
        elif m.group(3):
            out.append(("gp", int(m.group(3))))
        elif m.group(4):
            out.append(("clock", int(m.group(4)), m.group(5), int(m.group(6))))
        elif m.group(7):
            out.append(("delay",))
        elif m.group(8):
            body = []
            out.append(("rep", int(m.group(8)), body))
            stack.append(body)
        elif s == "]":
            stack.pop()
        elif s.startswith("KN"):
            cmd = "K"
        elif m.group(9):
            out.append(("star", m.group(9)))
            cmd = None
        elif m.group(10):
            c = m.group(10)
            if c == "X":
                out.append(("x",))
            elif c == "E":
                out.append(("end",))
            else:
                cmd = c
        elif m.group(11):
            a = int(m.group(11))
            b = int(m.group(12)) if m.group(12) else a
            if cmd and cmd != "K":
                out.append(("pins", cmd, list(range(a, b + 1))))
    return root


class Tester(sim.Sim):
    def __init__(self, cache, latch_low=True, edge_rise=False, osc_rest=0):
        super().__init__(cache, latch_low, edge_rise)
        self.osc_rest = osc_rest
        self.pin_net = {p: self.ids[n] for p, n in PINS.items()}
        for p, cid in ADDR_DRIVERS.items():
            c = next(c for c in self.comps if c["id"] == cid)
            self.pin_net[p] = next(q["net"] for q in c["pins"] if q["role"] == "out")
        self.net_pin = {n: p for p, n in self.pin_net.items()}
        self.level = {}          # pin/channel -> 0/1: the drive, or the expected level
        self.inp = set()         # pins the tester drives
        self.mask = set()
        self.drive = {}          # pin net -> the tester's level, while it drives it
        self.chip = {}           # pin net -> the chip's level, or None when its driver is off
        self.skipped = 0
        self.inertial = False
        self.latest = {}
        # the buffer card's video comparators, approximated from the Y/U/V DAC's logic inputs (the
        # drawing's labels, top to bottom): channel 58 is luminance above mid-level (PAL weights of
        # RED', GREEN', BLUE'), channel 45 is the sync level (N.SYNC low)
        dac = next(c for c in self.comps if c["type"] == "box_yuv")
        ins = sorted((p["y"], p["net"]) for p in dac["pins"] if p["role"] == "in")
        labels = ["N.BURST", "BLUE\"", "N.RED\"", "N.GREEN\"", "RED*", "N.GREEN*", "BURST*", "N.BURST*",
                  "N.BLUE*", "N.SYNC", "RED'", "BLUE'", "GREEN'", "N.HL"]
        self.dac = {lab: n for lab, (_, n) in zip(labels, ins)}
        self.virtual = {
            58: lambda: 1 if (0.30 * self.value[self.dac["RED'"]] + 0.59 * self.value[self.dac["GREEN'"]]
                              + 0.11 * self.value[self.dac["BLUE'"]]) >= 0.5 else 0,
            45: lambda: 1 - self.value[self.dac["N.SYNC"]],
        }

    # -- the pins: the tester's drive wins, then the chip's, then the buffer card's pull
    def resolved(self, net):
        if net in self.drive:
            return self.drive[net]
        v = self.chip.get(net)
        return v if v is not None else (0 if self.level.get(41, 0) else 1)

    def eval(self, ci):
        c = self.comps[ci]
        if c["type"] == "buf" and any(p["role"] == "en" for p in c["pins"]):
            en = self.ins(c, "en")[0]
            v = None if en else self.ins(c, "in")[0]
            out = next(p["net"] for p in c["pins"] if p["role"] == "out")
            self.schedule(out, v, sim.GATE_DELAY)
            return
        if c["type"] == "invs" and INVS_DELAY:
            v = self.ins(c, "in")
            out = next(p["net"] for p in c["pins"] if p["role"] == "out")
            self.schedule(out, 0 if (v and v[0]) else 1, INVS_DELAY)
            return
        super().eval(ci)

    def schedule(self, net, v, delay):
        # a gate's output change; with inertial delay, a later evaluation of the gate cancels a pending
        # change, so a pulse narrower than the gate delay never gets through (as in silicon)
        self.seq += 1
        if getattr(self, "inertial", False):
            self.latest[net] = self.seq
        sim.heapq.heappush(self.queue, (self.t + delay, self.seq, net, ("chip" if net in self.net_pin else "g", v)))

    def run_until(self, t_end):
        while self.queue and self.queue[0][0] <= t_end:
            t, seq, net, v = sim.heapq.heappop(self.queue)
            self.t = t
            if isinstance(v, tuple):
                if getattr(self, "inertial", False) and self.latest.get(net) != seq:
                    continue
                if v[0] == "chip":
                    self.chip[net] = v[1]
                    v = self.resolved(net)
                else:
                    v = v[1]
            if self.value[net] == v:
                continue
            self.value[net] = v
            if net in self.watch:
                self.trace[self.watch[net]].append((t, v))
            for ci in self.readers[net]:
                self.eval(ci)
        self.t = t_end

    def apply(self):
        """Puts the tester's drives on the pins (and the pull on floating ones)."""
        self.dirty = True
        for p, net in self.pin_net.items():
            if p in self.inp and p != 39:
                self.drive[net] = self.level.get(p, 0)
            else:
                self.drive.pop(net, None)
            self.set_net(net, self.resolved(net))

    def set_net(self, net, v):
        self.seq += 1
        sim.heapq.heappush(self.queue, (self.t, self.seq, net, v))

    def settle(self, d=None):
        self.run_until(self.t + (SETTLE if d is None else d))

    def pulses(self, n, pin):
        net = self.pin_net[39] if pin == 42 else self.pin_net[pin]
        rest = 0 if pin == 42 else self.level.get(pin, 1)
        self.dirty = False
        for i in range(n):
            t = max(self.t, getattr(self, "next_t", 0))
            self.run_until(t)
            last = i == n - 1
            if pin == 42 and CYCLE is not None:
                # one tester cycle: the oscillator rises at +R and falls at +F (F may reach the next
                # cycle's start); the last cycle of a burst stops at the strobe time +S
                r, f, st = CYCLE
                # f at or past the cycle's end: the oscillator stays high after the pulse and only
                # falls when the next cycle starts (the tester leaves channel 42 high between bursts)
                edges = ((t + r, 1), (t + f, 0)) if f < 2 * HALF or not HOLD_HIGH else ((t, 0), (t + r, 1))
                for at, v in edges:
                    self.seq += 1
                    sim.heapq.heappush(self.queue, (at, self.seq, net, v ^ OSC_INVERT))
                self.run_until(t + (st if last and st is not None else 2 * HALF) - 1)
                self.next_t = t + 2 * HALF
            elif pin == 42:
                self.set_net(net, 1 - self.osc_rest); self.run_until(t + HALF - 1)
                self.set_net(net, self.osc_rest); self.run_until(t + HALF + STROBE if last and STROBE is not None else t + 2 * HALF - 1)
                self.next_t = t + 2 * HALF
            else:
                self.drive[net] = 1 - rest; self.set_net(net, 1 - rest); self.run_until(t + HALF - 1)
                self.drive[net] = rest; self.set_net(net, rest); self.run_until(t + 2 * HALF - 1)

    def compare(self):
        # a strobe point applies after a clock; after a pin change with no clock since, let it settle
        if (STROBE is None and (CYCLE is None or CYCLE[2] is None)) or getattr(self, "dirty", True):
            self.settle()
        bad = []
        for p in sorted(self.mask):
            if p in self.virtual and VIDEO:
                got = self.virtual[p]()
                if got != self.level.get(p, 0):
                    bad.append((p, self.level.get(p, 0), got))
                continue
            if p not in self.pin_net or p == 39:
                self.skipped += 1
                continue
            got = self.value[self.pin_net[p]]
            if got != self.level.get(p, 0):
                bad.append((p, self.level.get(p, 0), got))
        return bad


def run(cache, prog, start=None, max_fail=50, trace=False, show=False, variant=(), probe=(), save=None, load=None):
    tst = Tester(cache, latch_low="latch-high" not in variant, edge_rise="edge-rise" in variant,
                 osc_rest=1 if "osc-high" in variant else 0)
    if "inertial" in variant:
        tst.inertial = True
        sim.GATE_DELAY = GATE
    tst.settle(0)
    super(Tester, tst).settle()
    tst.run_until(200)
    state = {"label": None, "fails": 0, "x": 0, "osc": 0, "bin": None}
    fails = []
    if load:
        with open(load, "rb") as f:
            tst, state = pickle.load(f)
        if "inertial" in variant:
            tst.inertial = True; tst.latest = getattr(tst, "latest", {})
            sim.GATE_DELAY = GATE

    def exec_ops(ops):
        for op in ops:
            k = op[0]
            if k == "label":
                state["label"] = op[1]
                if save and op[1] == save[0]:
                    with open(save[1], "wb") as f:
                        pickle.dump((tst, state), f)
            elif k == "pins":
                _, c, pins = op
                for p in pins:
                    if c in "HL":
                        tst.level[p] = 1 if c == "H" else 0
                    elif c == "M":
                        tst.mask.add(p)
                    elif c == "N":
                        tst.mask.discard(p)
                    elif c == "I":
                        tst.inp.add(p)
                    elif c == "O":
                        tst.inp.discard(p)
                tst.apply()
            elif k == "star":
                c = op[1]
                if c == "N":
                    tst.mask.clear()
                elif c == "L":
                    tst.level = {p: 0 for p in range(1, 81)}
                elif c == "I":
                    tst.inp = set(range(1, 81))
                tst.apply()
            elif k == "clock":
                _, n, sign, pin = op
                tst.pulses(n, pin)
                if pin == 42:
                    state["osc"] += n
            elif k == "delay":
                tst.settle()
            elif k in ("x", "gp"):
                bad = tst.compare()
                state["x"] += 1
                if k == "gp":
                    if not bad:
                        if trace:
                            print(f"T({state['label']}) GP({op[1]}) taken at osc {state['osc']}")
                        raise Jump(op[1])
                    continue
                if bad:
                    state["fails"] += 1
                    fails.append((state["label"], state["osc"], bad))
                    if trace or len(fails) <= max_fail:
                        desc = ", ".join(f"pin {p} ({PINS.get(p, 'A%d' % (p - 5))}) want {'HL'[1 - e]} got {'HL'[1 - g]}"
                                         for p, e, g in bad)
                        print(f"FAIL T({state['label']}) at osc {state['osc']}: {desc}")
                elif trace:
                    print(f"ok   T({state['label']}) at osc {state['osc']}")
                if show:
                    print("      " + " ".join(f"{p}={'LH'[tst.value[tst.pin_net[p]]]}" for p in sorted(tst.mask) if p in tst.pin_net and p != 39)
                          + "".join(f" n{n}={tst.value[tst.ids.get(n, n) if isinstance(n, str) else n]}" for n in probe))
            elif k == "rep":
                for _ in range(op[1]):
                    exec_ops(op[2])
            elif k == "end":
                raise StopIteration

    i = 0
    if start is not None:
        i = next(j for j, op in enumerate(prog) if op == ("label", start))
    while i < len(prog):
        try:
            exec_ops([prog[i]])
            i += 1
        except Jump as j:
            i = next(n for n, op in enumerate(prog) if op == ("label", j.label))
        except StopIteration:
            break
    print(f"{state['x']} compares, {len(fails)} failing; {state['osc']} oscillator cycles; "
          f"{tst.skipped} pin compares skipped (buffer-card channels)")
    return fails


if __name__ == "__main__":
    args = sys.argv[1:]
    opts = {"--from": None, "--max-fail": 50}
    trace = "--trace" in args
    show = "--show" in args
    variant = [a[2:] for a in args if a in ("--latch-high", "--edge-rise", "--osc-high", "--inertial")]
    probe = []
    if "--probe" in args:
        k = args.index("--probe")
        probe = [int(n) if n.isdigit() else n for n in args[k + 1].split(",")]
        del args[k:k + 2]
    save = load = None
    if "--save" in args:
        k = args.index("--save")
        save = (int(args[k + 1]), args[k + 2])
        del args[k:k + 3]
    if "--load" in args:
        k = args.index("--load")
        load = args[k + 1]
        del args[k:k + 2]
    if "--gate" in args:
        k = args.index("--gate")
        GATE = int(args[k + 1])
        del args[k:k + 2]
    if "--invs" in args:
        k = args.index("--invs")
        INVS_DELAY = int(args[k + 1])
        del args[k:k + 2]
    if "--video" in args:
        VIDEO = True
        args.remove("--video")
    if "--osc-invert" in args:
        OSC_INVERT = 1
        args.remove("--osc-invert")
    if "--hold-high" in args:
        HOLD_HIGH = True
        args.remove("--hold-high")
    if "--settle" in args:
        k = args.index("--settle")
        SETTLE = int(args[k + 1])
        del args[k:k + 2]
    if "--cycle" in args:
        k = args.index("--cycle")
        r, f, st = args[k + 1].split(",")
        CYCLE = (int(r), int(f), None if st == "end" else int(st))
        del args[k:k + 2]
    if "--strobe" in args:
        k = args.index("--strobe")
        STROBE = int(args[k + 1])
        del args[k:k + 2]
    if "--half" in args:
        k = args.index("--half")
        HALF = int(args[k + 1]); SETTLE = 4 * HALF
        del args[k:k + 2]
    args = [a for a in args if a not in ("--trace", "--show", "--latch-high", "--edge-rise", "--osc-high", "--inertial")]
    for o in list(opts):
        if o in args:
            k = args.index(o)
            opts[o] = int(args[k + 1])
            del args[k:k + 2]
    prog = parse(open(args[1]).read())
    run(args[0], prog, opts["--from"], opts["--max-fail"], trace, show, variant, probe, save, load)
