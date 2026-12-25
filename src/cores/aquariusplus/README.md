<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Aquarius+ and Aquarius+ Mini

The core is ported to C++ from the machine's own sources: the FPGA's Verilog, the ESP32's program and the author's emulator
([fvdhoef/aquarius-plus](https://github.com/fvdhoef/aquarius-plus), MIT; see `THIRD-PARTY-NOTICES.md`). Where the
emulator and the FPGA differ, the FPGA is followed. [`docs/aquariusplus.md`](../../../docs/aquariusplus.md) says how it
works, what was checked and what is open.

- `aquariusplus.cpp`: the banks, the ports, the speeds, the cassette, the controllers and the factory.
- `video.cpp`: the picture: text, tile map, bitmaps, sprites, palettes, its interrupts.
- `coprocessor.cpp`: the ESP32 as a program sees it: files, folders, clock, mouse, gamepads.
- `built_in_files.cpp`: the ESP32's own files, packed in `romfs.bin`.
- `programs.cpp`: loose programs put on a card with an `autoexec` that starts them.
- `keyboard.cpp`: a USB keyboard, its keys' places in the Aquarius's matrix and their characters.
- `tests/`: the ESP32's commands, the picture's order, both models, programs, saving, tapes, speeds and states.
- `tests/roms/aquariusplus/`: our own boot ROM and test program, run in the place of the machine's.

The sound is `devices/sound/ay3891x/`, the cards `devices/storage/sd_card/`.
