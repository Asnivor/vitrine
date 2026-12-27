# The Colour Genie core

EACA's Colour Genie EG2000 (the European and New Zealand models). The machine, firmware, controls,
settings, media and tests are in [`docs/cgenie.md`](../../../docs/cgenie.md) and the work log in
[`docs/cgenie-progress.md`](../../../docs/cgenie-progress.md).

- `cgenie.cpp` — the machine: the clocks, the memory map, the control port, the AY and its joystick
  ports, the cassette, the EG2013's memory map, the monitor feed, media and services.
- `video.cpp` — the 40-column text and 160 x 96 four-colour display from the 6845's registers, the
  16-colour palettes and the background/border.
- `keyboard.cpp` — the scanned matrix and the on-screen keyboard.
- `tape.cpp` — MAME's `.cas` (with the two-sample-a-bit encoding the ROM's reader needs).
- `disk.cpp` — the EG2013: its WD1793 (the shared `Wd1772` set to be one), the drive/side latch and the 25 ms timer.
