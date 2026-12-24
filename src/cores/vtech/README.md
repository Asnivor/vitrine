# The VTech Laser/VZ core

The VTech Laser 110/200/210/310 and the Dick Smith VZ-200/VZ-300 (see `docs/vtech.md`).

| File | What it holds |
|---|---|
| `vtech.cpp/.h` | The core: the settings, firmware ids, controller, media slots (tape, `.vz` snapshots, the two disk drives), and the debug, trace, memory-domain and on-screen-keyboard services. |
| `machine.cpp/.h` | The machine: the Z80 and its bus, the latch at &6800, the keyboard matrix, the 2K video RAM at &7000, the MC6847 host (fetch, render, the PAL line insertion), the memory expansion, the joystick interface, the speaker through `StereoSynth`, the disk controller and the tape deck. |
| `keyboard.cpp/.h` | The 45 keys with their matrix positions and legends, and the on-screen keyboard's five rows. |
| `disk.cpp/.h` | The VZ DOS `.dsk` layout (40 tracks x 16 sectors of 128 bytes), written here and read by `devices/storage/floppy/formats/vtech`, and the bit-banging controller (MAME's `floppy.cpp`/`vt_dsk.cpp`). |
| `tape.cpp/.h` | MAME's VTech 1 cassette waveform as the shared tape deck's periods (`.cas`/`.cvz`). |
| `tests/vtech_tests.cpp` | The tests (`[vtech]`); the local firmware and TOSEC media make them skip when absent. |

The shared MC6847 (`src/devices/video/mc6847`, XRoar's) is used unchanged; the machine supplies its bytes, INV and
A/S, and the 312-line PAL field exactly as `src/cores/dragon/machine.cpp` does. The shared Z80, tape deck, synth and
MediaQueue are likewise unchanged.

The core was written from the VZ-200 and VZ-300 Technical Reference Manuals and MAME's `vtech1.cpp`, `vt_cas.cpp`,
`vt_dsk.cpp` and `floppy.cpp`; see `THIRD-PARTY-NOTICES.md` and `docs/vtech.md`.
