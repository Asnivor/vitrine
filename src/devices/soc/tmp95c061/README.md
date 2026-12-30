<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Toshiba TMP95C061

What this controller has round its TLCS-900/H (`devices/cpu/tlcs900h`): interrupts with priorities, four channels that
move data in an interrupt's place, two pairs of timers of eight bits, two of sixteen, an analogue converter, a watchdog
and the selects of outside memory. The Neo Geo Pocket's own chip has the same parts at the same addresses.

It is a rewrite of ares @ 620acad1fa `ares/ngp/cpu` (ISC, Near). The machine owns the processor and calls `serve()`
between two instructions, `step()` with every clock that goes by, and `read()` and `write()` for 00h to 7Fh.

Where it differs from ares:

- The fifth timer's captured counts are read back from their own registers. The second pair, as a pulse of any length,
  clears its own counter, and TI5 captures into the second place.
- The port PA3 drives TO3 when its own function bit says so.
- The pins always reach the interrupts and timers. ares lets the ports' directions stop them, the other way round.
- A pin that moves while its interrupt is off isn't remembered.
- A transfer is asked for at the time it could be taken, not only when an interrupt comes.

## Open

- The serial channels keep what is written to them and send nothing.
- The pattern generators and the memory refresh only have their registers.
- How long the watchdog waits isn't known. It is a second here, as in ares.
- The ports read back what was written, not what is at the pins.
