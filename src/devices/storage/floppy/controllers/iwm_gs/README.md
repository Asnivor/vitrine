<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple IWM (Apple IIGS)

The Integrated Woz Machine: the drive port's lines, the mode, status, handshake and data registers, and the read and
write shifters in synchronous (Disk II) and asynchronous modes, at 4 us and 2 us a cell. It works in time, not in bits:
the drive gives it flux transitions, so a disk's cell timing and a program's polling meet as they do on the machine.
Synchronous writing is clocked by the bus's Q3, counted by the host.

**Ported from** MAME's `src/devices/machine/iwm.cpp` (BSD-3-Clause, Olivier Galibert): the register semantics, the
window state machine and its delays.

**Different from MAME:** writing hands over one bit cell at a time, which the drive puts in its next cell, so a slightly
slow or fast writer never drops or doubles a cell of the image.

The class knows nothing of the machine. **To be joined at merge** with the IWM the Macintosh branch is writing: this
folder's name marks it as the Apple IIGS's until then.

**Tests:** `tests/iwm_gs_tests.cpp`, with the drives of `drives/apple`.
