# The Philips P2000T and P2000M core

The Philips P2000T (teletext display on a TV) and P2000M (80-column monitor), see
[`docs/p2000t.md`](../../../docs/p2000t.md).

| File | What it holds |
|---|---|
| `p2000t.cpp/.h` | The core: settings, firmware ids, controller, cartridge and tape media slots, default bindings, and the memory-domain, debug, trace and on-screen-keyboard services. |
| `machine.cpp/.h` | The machine: the Z80 at 2.5 MHz, 50 Hz exact frame, memory map with the six RAM fittings and port &94 banks, I/O ports, shared Z80 CTC with channel 3 on VSYNC, SAA5050 teletext rendering for the P2000T, 80-column attribute display for the P2000M, 1-bit speaker through `StereoSynth`, and the MDCR transport with loader acceleration. |
| `mdcr.cpp/.h` | MAME's MDCR220 mini cassette: the phase decoder in 1/35 MHz units, ports &10/&20, transport, recording to CSW and the `.cas` waveform reader. |
| `printer.h` | The printer on the serial connector. |
| `disk_board.cpp/.h` | The extension board's floppy controller with its two drives: the uPD765, the byte and control latches, and the wiring to the CTC. |
| `cpm_board.h` | Philips' CP/M board's memory map and RAM, and the 256K RAM disk. |
| `keyboard.cpp/.h` | The 74-key keyboard matrix and legends, and the on-screen keyboard's five physical rows. |
| `tests/p2000t_tests.cpp` | The tests (`[p2000t]`); local firmware and TOSEC media make them skip when absent. |

Shared devices reused unchanged: the Z80, Z80 CTC, SAA5050, uPD765, band-limited synth, one-bit beeper, tape deck,
tape formats and CRT/video helpers. The shared touch points are `src/cores/registry.cpp`,
`src/cores/CMakeLists.txt`, `tests/CMakeLists.txt`, `src/frontend/ui.cpp` (`kKeySizes`), `ui/theme.rcss`
(`.osk.p2000t`) and `src/frontend/app.cpp` (TV/monitor bezel).
