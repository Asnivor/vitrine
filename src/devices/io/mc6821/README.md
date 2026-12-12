<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6821 PIA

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
