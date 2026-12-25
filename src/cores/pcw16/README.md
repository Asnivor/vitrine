<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Amstrad PcW16

Amstrad's last word processor, of 1995 (core id `pcw16`).

- `pcw16.{h,cpp}`: the machine and its factory: memory and its waits, the floppy, serial and printer ports.
- `anne.{h,cpp}`: what else is in Amstrad's Anne chip: the picture, the keyboard's port and the clock.
- `mouse.{h,cpp}`: the serial mouse, of Mouse Systems' kind.
- `tests/`: its test ROM is in `tests/roms/pcw16`; the rest needs the local ROM and disks, and is skipped without them.

The keyboard is the PC's (`devices/io/i8042/at_keyboard`, with its keys in `cores/ibmpc/keyboard_layouts`), the flash memory
`devices/nvram/i28f008sa`, and what it shares with the CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings
and open items are in [`docs/pcw16.md`](../../../docs/pcw16.md). Anne is written from Amstrad's specification; the ports of the other
chips are ported from MAME (GPL-2.0-or-later), see `THIRD-PARTY-NOTICES.md`.
