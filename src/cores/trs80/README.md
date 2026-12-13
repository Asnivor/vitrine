# The TRS-80 core

Tandy's TRS-80 Model I (Level I and Level II, with or without the Expansion Interface) and Model III. The
machine, its firmware, controls, settings, media and tests are in [`docs/trs80.md`](../../../docs/trs80.md) and
the work log in [`docs/trs80-progress.md`](../../../docs/trs80-progress.md).

- `trs80.cpp` — the machine: clocks, memory map, ports, interrupts, cassette port, speaker, /CMD quickload,
  media and services.
- `keyboard.cpp` — the scanned matrix and the on-screen keyboard.
- `video.cpp` — the 6 x 12 and 8 x 12 character display and block graphics.
- `tape.cpp` — MAME's `.cas` signal, as one tape block.
- `disk.cpp` — the FD1771/FD1793 wrapper and the JV1, JV3 and DMK images.
