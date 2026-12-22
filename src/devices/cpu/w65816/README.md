<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# W65C816S

`W65816<Link>`: the Western Design Center's 16-bit 6502, as the Apple IIGS and the Super Nintendo's 5A22 have it. It has
every instruction in both modes, the decimal mode, the interrupts, ABORT, WAI and STP.

## Origin

Vitrine's own code, from the W65C816S data sheet (Western Design Center): table 5-7 gives the address on the bus in
every cycle of every addressing mode. The SingleStepTests set settled what the data sheet leaves open:
- in emulation mode with D page-aligned, the 6502's own direct-page modes wrap within the page. `[dp]`, `[dp],Y` and
  PEI don't;
- the 65816's own stack instructions (JSL, RTL, PEA, PEI, PER, PHD, PLD, PLB, JSR (abs,X)) leave page 1 in emulation
  mode while they run, and S's high byte is 1 again at their end;
- a read-modify-write's middle cycle has RWB low in emulation mode, but VDA is low too, so nothing is written;
- WDM's second byte isn't read.

## Model

The processor drives the machine. `execute()` runs one instruction and calls `Link` once a cycle, so that a machine with
stretched cycles (the IIGS's slow side, the SNES's three memory speeds) lets that much time pass inside the call. `Link`
has `read(address, kind)`, `write(address, value)` and `internal(address)`, called directly. `kind` says what VDA, VPA
and VPB would: an opcode, an operand, data or an interrupt vector.

- Interrupts are sampled as each cycle starts, so the one an instruction's last cycle begins with decides. CLI, SEI, REP,
  SEP and PLP change I after that; RTI before it.
- A block move is one `execute()` for each byte, and WAI and STP one for each cycle they wait. A machine never has to
  stop in the middle of an instruction.
- ABORT lets the instruction run to its end, undoes its register changes and stacks its own address. The writes it made
  stand, as on the chip.
- RDY is the machine's business: it lets time pass inside `Link`.

`w65816_disassembler.*` lists one instruction. The caller gives M and X, which decide how long an immediate operand is.

## Tests

`[w65816]` runs the SingleStepTests 65816 set (MIT, github.com/SingleStepTests/65816): each case has the registers and
memory before and after, and every cycle's address, data and pins. All 5,080,400 cases pass. The quick run takes 500 a
file from `tests/data/local/w65816/v1`; `[.w65816-full]` takes them all. `tests/data/w65816/single_step_sample.json`, two
cases of each file, is committed. The program tests cover reset, the interrupts' timing, WAI, STP, ABORT and an
interrupted MVN.

Not checked: an NMI that arrives during a BRK or IRQ sequence (it is taken after it).
