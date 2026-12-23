# TT030 and Falcon030: progress

A working note for whoever carries on; it goes when the work is done. Branch `cl/falcon`.

- A core of its own, `src/cores/atari030`, over the parts of `src/cores/atarist` (keyboard, disks, ports, DMA sound, the
  Mega STE's SCU and SCC): the ST models are untouched. One board clock of 32.084988 MHz.
- **TT030**: written, not built yet. `atari030.cpp` the board, `tt_video`, `tt_scsi`, `nvram`, `storage`, `firmware`.
- **Falcon030**: not begun. Planned: `videl`, `crossbar`, the DSP in `src/devices/cpu/dsp56001`, IDE on `IdeChannel`.
- Then: cards, presets, `docs/atari030.md`, READMEs, the shelf and `loading.cpp`, `docs/firmware.md`.
