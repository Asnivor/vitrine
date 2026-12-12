<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6821 PIA

Two models live here: `Mc6821` (below), the simple one the Opus Discovery uses, and `Pia6821`, the
full chip the Dragon uses (see the end).

Motorola's Peripheral Interface Adapter: two 8-bit ports A and B, each with a data direction register
and a control register, and the control lines CA1, CA2, CB1 and CB2. Used by:
- the Opus Discovery: port A for its drive select, side, density, printer BUSY and joystick enable; port B
  and CB2 for its printer port;
- the Atari 8-bit computers: port A for joysticks 1 and 2, port B for joysticks 3 and 4 (400/800) or the
  XL/XE's memory controller, CA2 the cassette motor, CB2 the SIO command line, CA1 and CB1 the SIO bus's
  PROCEED and INTERRUPT lines (the Atari wires the register selects crossed: the machine maps them).

**Written from:** Motorola's MC6821 data sheet (the register selection, the DDR access bit, the control
lines' modes and interrupt flags). Vitrine's own code.

## What it does

- **Registers:** RS1 and RS0 pick the register.
  - 0: port A's data (CRA bit 2 set) or its DDR (bit 2 clear).
  - 1: CRA.
  - 2 and 3: the same for port B.
- **Reads:**
  - Port A reads its pins: an output as driven, an input as the outside holds it (`input_a`, &FF
    with nothing there: port A's pull-ups).
  - Port B reads its output register on output bits.
  - `read()` has no side effects; `read_access()` is the bus's read, which clears a port's interrupt
    flags (CRx bits 6-7) when its data register is read.
- **CA1 and CB1:** the edge CRx bit 1 picks (1 rising, 0 falling) sets CRx bit 7 and, with CRx bit 0,
  asserts IRQA/IRQB (`irq_a()`, `irq_b()`).
- **CA2 and CB2 as outputs** (CRx bit 5 set):
  - With bit 4 set, the line follows bit 3 (manual mode).
  - CB2 with bit 4 clear: a write of port B's data takes it low; with bit 3 set that is a one-cycle
    pulse, else until CB1's active edge.
  - `cb2_fell()` reports each fall, so the owner can take port B's byte as a printer would.
- **CA2 and CB2's edge latches** (CRx bit 6, Acid800's PIA test vectors): CA2 driven low in manual mode and then
  put in a rising-edge input mode sets CRA bit 6; CB2 driven low then high and then put in any input mode sets CRB
  bit 6 (the Atari OS meets this on every SIO command). Pulse mode cancels the pending edge, handshake mode doesn't;
  an output mode clears bit 6; with CRx bit 3 in input mode bit 6 asserts the IRQ.
- **Not modelled:** edges on CA2 and CB2 from outside as inputs; CA2's read strobe modes.

## Tests

`tests/mc6821_tests.cpp`:
- the DDR and data registers through CRA/CRB bit 2;
- port A reading its pins and port B its outputs;
- CA1 and CB1 interrupts and their clearing; CA2's manual output;
- CB2's manual mode and write strobe.

## Pia6821: the full chip

`pia6821.{h,cpp}`, ported from **XRoar**'s `src/mc6821.c` (Ciaran Anscomb, GPL-3.0-or-later; commit 0b5fe36a,
2026-12-07): the Dragon's two PIAs (`cores/dragon`). Changed: a class with its timed events as absolute times the
owner runs (no event queue or delegates), savestates in Vitrine's archive.

- **The ports' electrics:** side A has pull-ups (an input reads high unless the outside sinks it); side B sources
  and sinks. The owner sets `in_sink`/`in_source`; `value_a()`/`value_b()` are what the outside sees.
- **Cx1** interrupt inputs on either edge (CRx bit 1), with **IRQA/IRQB** rising about 1 us after the edge (the
  data sheet's tRS3); reading the data register clears the flags.
- **Cx2** as an interrupt input, or an output: set/reset (CRx bits 4-3), the read strobe (A) or write strobe (B)
  restored by Cx1 or by E, each strobe falling a short delay after the access.
- Each source's enable gates the delayed IRQ, which is inhibited only if both are disabled (Ian Wellock's
  finding, in XRoar).

Kept apart from `Mc6821` so the Opus's states and behaviour stay exactly as they were.

Tests: `tests/pia6821_tests.cpp` (DDR/data, the pull-ups, CA1/CB1 edges and IRQ delays, the flags' clearing, CA2
and CB2 outputs, the strobes).
