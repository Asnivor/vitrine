# The TRS-80 core

Tandy's TRS-80 Model I (Level I and Level II, with or without the Expansion Interface), Model III,
Model 4 and Model 4P, and EACA's compatibles: the Video Genie (System 80, PMC-80), the Genie I and II and the
HT-1080Z, the LNW80, the Aster CT-80, the Lobo MAX-80 and the Genie III. The machine, its firmware, controls, settings, media and tests
are in [`docs/trs80.md`](../../../docs/trs80.md) and
the work log in [`docs/trs80-progress.md`](../../../docs/trs80-progress.md).

- `trs80.cpp` — the machine: clocks, memory maps, ports, interrupts, cassette port, speaker, /CMD quickload,
  media and services.
- `keyboard.cpp` — the scanned matrix and the on-screen keyboard.
- `video.cpp` — the 6 x 12, 8 x 12 and Model 4 80 x 24 character displays and block graphics.
- `graphics_board.cpp` — the Model 4's high-resolution graphics board.
- `lnw80_video.cpp` — the LNW80's four video modes.
- `aster_video.cpp` — the Aster CT-80's VDU board: its 6845, two character sets and deglitcher.
- `genie3.cpp` — EACA's Genie III, likewise.
- `max80.cpp` — the Lobo MAX-80, a machine of its own on the shared parts (`cores/shared`).
- `tape.cpp` — MAME's `.cas` signal, as one tape block.
- `disk.cpp` — the FD1771/FD1793 wrapper and the JV1, JV3 and DMK images.
