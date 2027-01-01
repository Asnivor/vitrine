<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Nascom core (`nascom`)

The Nascom 1 and Nascom 2 single-board computers (Vitrine's own, with MAME's
`src/mame/nascom/nascom1.cpp` as a GPL-2.0-or-later reference for the memory
map, keyboard matrix, ports, UART wiring, cassette modulation and character
layouts).

- `nascom.cpp`, `nascom.h`: the machines, the Z80 bus and wait state, the
  48 x 16 memory-mapped character display through `CrtMonitor`, MediaBay
  (cassette, `.nas` snapshot and `.chr` character set), debug services and savestates.
- `keyboard.cpp`, `keyboard.h`: the 8 x 7 keyboard matrix, the printed rows
  and the PC default bindings.
- `uart.cpp`, `uart.h`: the AY-3-1015 / HD-6402 UART as the Nascoms strap it.
- `cassette.cpp`, `cassette.h`: the Nascom 1/2 cassette waveform (Kansas City
  FSK and the Nascom 1 pulse modulation) of a `.cas` file's blocks, which
  `devices/storage/tape/formats/nascom_cas` reads.
- `disks.cpp`, `disks.h`: Lucas Logic's floppy card, after MAME's `src/devices/bus/nasbus/floppy.cpp`.
- `video_card.cpp`, `video_card.h`: the Advanced Video Card, after its manual and MAME's `avc.cpp`.
- `tests/`: the core's Catch2 tests (`[nascom]`); `disk_tests.cpp` has the disks and the card.

The full documentation is in `docs/nascom.md`.
