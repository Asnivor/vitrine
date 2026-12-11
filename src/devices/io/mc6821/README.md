<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6821 PIA

Two models live here: `Mc6821` (below), the simple one the Opus Discovery uses, and `Pia6821`, the
full chip the Dragon uses (see the end).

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
