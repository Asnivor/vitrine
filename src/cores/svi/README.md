# SVI core

The Spectravideo SVI-318 and SVI-328 (core id `svi`). The design, research and status are in
[`docs/svi.md`](../../../docs/svi.md).

- `svi.cpp`: the machine:
  - the Z80 at 3.58 MHz with the M1 wait;
  - the banks switched by the PSG's port B, with the cartridge and the SV-803/SV-807 RAM cards;
  - the TMS9918A/9929A, the PSG with its joystick port, the PPI's keyboard, cassette and key click;
  - the tape (the SVI CAS, WAV and CSW, with the BIOS's poll loops accelerated), the cartridges and the services.
- `keyboard.*`: the 11 x 8 matrix (MAME's wiring) and the on-screen keyboard's SVI-328 layout.
- `disk.*`: the SV-801 (a WD1793 and two 5.25" drives) and MAME's SVI .dsk layout.
- `text_card.*`: the SV-806 80-column card (derived from MAME's `sv806.cpp`, GPL-2.0-or-later).
- the optional SV-802 printer interface, using `src/cores/shared/parallel_printer.h`.
- `tests/svi_tests.cpp`: the models' boot and typing, determinism and states, a cartridge, a CAS load (real time and
  accelerated), the disk's read/write round trip and the SV-802 printer.

It brought one shared piece: the SVI CAS tape format, `src/devices/storage/tape/formats/svi_cas`.

Vitrine's own code, written from the service manual and the community's documentation; MAME's driver (GPL-2.0+) and
formats (BSD-3-Clause) were ported where noted in the files.
