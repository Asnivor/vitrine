# The Philips VG-5000 core

The Philips VG-5000 (and its Radiola and Schneider versions), see [`docs/vg5000.md`](../../../docs/vg5000.md).

| File | What it holds |
|---|---|
| `vg5000.cpp/.h` | The core: settings, firmware ids, controller, media slot (tape), and the memory-domain, debug, trace and on-screen-keyboard services. |
| `machine.cpp/.h` | The machine: the Z80 at 4 MHz with its M1 wait state, the 16K system RAM and its 16K/32K expansion, the EF9345 on ports &8F/&CF, the keyboard on ports &80-&87, the joysticks, printer latch and cassette/sound port &AF, the CRT monitor feed (sharp RGB), the 1-bit sound through `StereoSynth`, and the tape deck with loader acceleration. |
| `keyboard.cpp/.h` | The 63-key AZERTY keyboard: matrix ports and bits, legends (including the 33 CTRL-layer BASIC instructions and the accented characters), and the on-screen keyboard rows. |
| `tape.cpp/.h` | MAME's VG-5000 `.k7` cassette waveform as the shared tape deck's periods; WAV and CSW go through the shared readers. |
| `tests/vg5000_tests.cpp` | The tests (`[vg5000]`); local firmware and TOSEC media make them skip when absent. |

The shared `devices/video/ef9345` (the EF9345/TS9347 video controller) is new; the shared Z80, tape deck, tape
formats, synthesizer, one-bit beeper and CRT monitor are reused unchanged.
