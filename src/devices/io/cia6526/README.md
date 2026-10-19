<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CIA 6526 / 8521

MOS's Complex Interface Adapter: the C64's two I/O chips (keyboard, joysticks, the serial bus, the
VIC-II's bank, the user port), and the 1571's and the Amiga's later.

**Ported from:** VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64),
`VCCore/Components/CIA/CIA.cpp`, `CIARegs.cpp`, `TOD.cpp`. Those files are dual-licensed GPL-3.0-or-later
or MPL-2.0; Vitrine takes them under the GPL. VirtualC64's timer and interrupt model follows Wolfgang
Lorenz's "A Software Model of the CIA6526", with Hoxs64's and VICE's findings.

**The serial shift register is VICE's** (github.com/VICE-Team/svn-mirror, `vice/src/core/ciacore.c`,
GPL-2.0-or-later): its "sdr_delay" line, the shifter's load and toggles, the flag two cycles after the last bit,
and the extra flags from VICE bug 1219's measurements when the direction changes. It replaced VirtualC64's,
which failed every one of VICE's `cia-sdr` tests. Its timer A hook sits a cycle later than VICE's, since this
timer A's underflow is seen a cycle sooner: that alignment was found by searching against the tests
(docs/c64-testprogs.md).

## The model

- **The delay pipeline.** Writes and underflows set bits in a 64-bit word that shifts one stage a
  cycle; each stage is an event *n* cycles on (count, load, set INT, clear ICR...). So a timer started
  by a write counts from the third cycle after it, a stopped timer loads its latch when the high byte
  is written, and an underflow's INT comes a cycle later.
- **Timers:** A and B, continuous or one-shot, forced loads, B counting A's underflows (CNT is held
  high on the C64), PB6/PB7 pulse or toggle outputs.
- **Interrupts:** ICR flags each source; IMR enables them. Reading the ICR clears it and drops INT,
  and drops interrupts already on their way. The models differ:
  - **6526 (old):** the "timer B bug": an underflow in the very cycle the ICR is read doesn't show.
  - **8521 (new):** INT comes a cycle later, and the ICR read shows bit 7 early.
- **Ports:** each pin is driven by its data register where DDR is 1, otherwise pulled up. The
  machine pulls pins low from outside (`set_port_a_input` / `set_port_b_input`), as a keyboard matrix
  or joystick does. `port_a_driven()` gives what the CIA itself drives, for the keyboard scan.
- **Time of day:** BCD tenths, seconds, minutes and 12-hour hours with PM in bit 7.
  - The machine calls `tod_pulse()` at the mains frequency, and CRA bit 7 divides by 5 (50 Hz) or
    6 (60 Hz). The wrong setting runs fast or slow, as on the chip.
  - Reading the hours latches the time until the tenths are read.
  - Writing the hours stops it until the tenths are written; writing 12 flips AM/PM.
  - The alarm (CRB bit 7 set when writing) raises ICR bit 2 on a match.
- **Serial register:** output mode, clocked at half timer A's underflow rate, with its interrupt
  after 8 bits.

## Differences from VirtualC64

- No sleeping: the chip ticks every cycle (VirtualC64 skips idle stretches as an optimisation).
- **The time of day is driven by the mains pulses** through the CRA divider. VirtualC64 counts CPU
  cycles to a tenth.
- **The alarm is also checked when the time or the alarm is written,** not only when it counts.
- **FLAG's interrupt goes through the pipeline** like the other sources, a cycle on. VirtualC64 sets
  it at once.
- **Restoring PB6 on a CRA write** tests PB6's own pulse; VirtualC64's tests PB7's.
- Counting CNT edges and the serial input mode are not modelled yet (nothing on a C64 drives CNT).

## Tests

`tests/cia6526_tests.cpp`: the timers' start latency and period, one-shot mode, the ICR's read and
masking, the ports and PB6, and the time of day's counting, latch, AM/PM quirk and alarm. VICE's CIA
testprogs come with the C64's accuracy phase (docs/c64.md §6).
