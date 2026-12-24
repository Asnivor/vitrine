<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Disk II controller

Two 5.25-inch drives share Q6, Q7, the data latch and the motor enable. The phase lines move the
selected head in half and quarter tracks. The motor remains active for one second after the off
switch. Drive position and registers are serialised separately from mounted media.

A machine can have up to four drives: the number is the constructor's, and `select()` chooses one where the machine has
lines of its own for it (the Apple III). With two, the savestate is as it was.

## The logic state sequencer

With the 341-0028 sequencer PROM loaded (`set_sequencer`), the card runs the PROM's logic state
sequencer as the real card does. It is clocked by the bus's Q3: two ticks every CPU cycle, about
2.045 MHz. Each tick assembles the ROM index from the state, Q7, Q6, the data register's high bit and the
drive's read pulse, executes the command's low nibble on the data register (CLR, NOP, SL0, SR, LOAD,
SL1) and moves to the command's high nibble.

The disk turns independently of the sequencer clock. A cell holding a 1 presents one read pulse; after
two zero cells the MC3470 read amplifier can no longer find the clock, so each further zero cell
returns noise from a seeded xorshift32 source.

The scanline's long cycle stretches Q3 with it (Sather, *Understanding the Apple II*, chapter 9), so it
carries two ticks like any other cycle. RWTS loads a new byte every 32 CPU cycles, and a written byte is
exactly its eight bit periods.

Writing uses the sequencer's own output: with Q7 high the state's bit 3 is the head's write level, and
at each cell boundary a change of that level records a flux transition. Q6H also loads the data
register at the write strobe. DOS's read loop (`LDA $C08C,X`, `BPL`) and write loop (`STA $C08D,X` then
a read of `$C08C`) drive both paths directly.

The IIc's IWM is out of scope and keeps the older model.

## Without the PROM

If the 341-0028 dump is missing, or on the IIc, the controller keeps the bit-level approximation: a
latch hold and a read acknowledgement stand in for the sequencer, and cells shift one bit each. Sector
and NIB images use four CPU cycles per cell for compatibility with that write timing; WOZ keeps its
recorded timing. A machine without the dump reports once that disk timing is approximate. The 341-0027
boot firmware belongs to the machine's slot bus.

This is original Vitrine code; the sequencer follows apple2js's `WozDiskDriver` (see
`THIRD-PARTY-NOTICES.md`). Tests run with `[disk2]` and `[apple2]`; the sequencer tests read
`tests/data/local/firmware/apple2/a2diskii_341-0028-a.rom` and skip when it is absent.
