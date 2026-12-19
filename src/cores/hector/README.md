<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Micronique Hector core

The Interact Family Computer, Victor, Hector 1, Hector 2HR, 2HR+, HRX (with the Disc II or mini
Disc) and MX 40c/MX 80c (core id `hector`). The design, research, status and open items are in
[`docs/hector.md`](../../../docs/hector.md).

- `hector.cpp`, `hector.h`: the machines, models, memory maps, the I8255, colour and sound latches,
  the Disc II Z80 and uPD765, the mini-disc WD1793, media slots, savestates and debug services.
- `keyboard.cpp`, `keyboard.h`: the matrix, the keys' legends (AZERTY on the French models), the
  joysticks and paddles, the on-screen keyboard rows and the default PC bindings.
- `video.cpp`, `video.h`: the low- and high-resolution 4-colour bitmaps, the MX 80c monochrome
  mode, the palette register and the border.
- `tests/hector_tests.cpp`: boot menus, typing, video and palette, real Interact/Hector 1 tapes,
  TOSEC `.k7`/`.bin`, SAVE recording and reload, sound, controls, disks and savestate replay.

Shared devices it brought: `src/devices/sound/sn76477` and
`src/devices/storage/tape/formats/hector_tape`. The shared uPD765 gained a DMA mode for the Disc II.
