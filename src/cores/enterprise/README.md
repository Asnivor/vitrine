<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Enterprise 64 and 128 core

The two Enterprise machines: EXOS 2.0/2.1, Dave (paging, wait states, interrupts, keyboard, stereo
sound) and Nick (line parameter table, video modes, palette, video interrupt), with EXDOS disks,
tapes and cartridges. See [docs/enterprise.md](../../../docs/enterprise.md) for the status, the open
items, the firmware and the tests.

`program_disk.h` makes a disk of a program's files, which is how `.com` and `.bas` files are loaded.
