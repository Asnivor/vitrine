<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MB89352

`Mb89352`: Fujitsu's SCSI protocol controller ("SPC"), as an initiator with one disk on its bus.

- **Ported from** MAME `src/devices/machine/mb87030.cpp` (Sven Schnelle, BSD-3-Clause,
  `licenses/MAME-x68000-BSD-3-Clause.txt`): the registers, when each interrupt comes, and a transfer's rules (the
  phase check, termination mode, the last message byte left acknowledged). MAME steps the bus's lines one at a time on
  timers; here a handshake is one step of 4 clocks, since `ScsiDisk` is the only other device on the bus.
- **Checked against** *Inside X68000*'s SPC chapter: the register map, MBC, SSTS and SERR.
- **Not modelled:** being a target, reselection, arbitration against another initiator, the diagnosis mode's own bus,
  parity.
- **Tests:** `tests/mb89352_tests.cpp` (`[mb89352]`): selection and its timeout, an INQUIRY by program transfer, a block
  written and read by DMA, a phase mismatch, a message's acknowledgement, disconnection, and a state.
