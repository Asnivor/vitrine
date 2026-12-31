<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Acorn Atom

The Atom in 2K, 5K and 12K, with and without the floating-point ROM and with the Acorn disk pack.
`docs/atom.md` covers the models, the hardware, the firmware, the tests and the open items.

## Where it comes from

Vitrine's own machine. MAME's `atom.cpp` (BSD-3-Clause) was the reference for the memory map, the 8255
and MC6847 wiring, the keyboard matrix, the `.atm` header and the disk pack's 8271 placement; no MAME
code was copied. The shared chips live in `src/devices/`:

- the 6502 (`cpu/m6502`, floooh/chips, zlib);
- the 8255 (`io/ppi8255`), the 6522 (`io/via6522`, from b2);
- the MC6847 (`video/mc6847`, from XRoar, GPL-3.0-or-later);
- the 8271 (`storage/floppy/controllers/i8271`, from beebjit, GPL-3.0);
- the tape deck (`storage/tape/deck`, from BizHawk) and the UEF reader (`storage/tape/formats/uef`,
  from beebjit);
- `StereoSynth` (`sound/synth`, from BizHawk).

## Files

- `machine.{h,cpp}`: the machine.
  - The VDG's 14.31818 MHz master clock with the 6502 at 1 MHz, the MC6847's line and field events.
  - The 8255: keyboard columns and rows (CTRL and SHIFT on port B, REPT and FS on port C), the VDG
    mode and CSS, the cassette output and the 2400 Hz reference, the speaker.
  - The optional 6522: port A and CA2 feed the always-ready parallel printer, PA7 the busy line and
    CA1 the acknowledge.
  - The RAM decoding for 2K, 5K and 12K, the floating-point and DOS ROMs, the 8271 and its drives,
    the tape deck and the `.atm` quickload.
- `keyboard.{h,cpp}`: the matrix positions, the legends and the on-screen keyboard.
- `atom.cpp`: the core: settings, controller, firmware, media and services.
