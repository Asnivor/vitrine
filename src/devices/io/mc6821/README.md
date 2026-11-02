<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6821 PIA

Motorola's Peripheral Interface Adapter: two 8-bit ports A and B, each with a data direction register
and a control register, and the control lines CA1, CA2, CB1 and CB2. The Opus Discovery uses one:
- port A for its drive select, side, density, printer BUSY and joystick enable;
- port B and CB2 for its printer port.

**Written from:** Motorola's MC6821 data sheet (the register selection, the DDR access bit, CB2's
output modes). Vitrine's own code.

## What it does

- **Registers:** RS1 and RS0 pick the register.
  - 0: port A's data (CRA bit 2 set) or its DDR (bit 2 clear).
  - 1: CRA.
  - 2 and 3: the same for port B.
- **Reads:**
  - Port A reads its pins: an output as driven, an input as the outside holds it (`input_a`, &FF
    with nothing there: port A's pull-ups).
  - Port B reads its output register on output bits.
- **CB2 as an output** (CRB bit 5 set):
  - With bit 4 set, CB2 follows bit 3 (manual mode).
  - With bit 4 clear, a write of port B's data takes CB2 low. With bit 3 set that is a one-cycle
    pulse.
  - `cb2_fell()` reports each fall, so the owner can take port B's byte as a printer would.
- **Not modelled:**
  - CA1 and CB1 as inputs, and the interrupts they raise (IRQA, IRQB).
  - CA2 as an output.
  - The Opus wires none of these to anything Vitrine models. A CB2 held low until CB1's edge is
    restored at the next control write.

## Tests

`tests/mc6821_tests.cpp`:
- the DDR and data registers through CRA/CRB bit 2;
- port A reading its pins and port B its outputs;
- CB2's manual mode and write strobe.
