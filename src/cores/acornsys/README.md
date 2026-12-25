<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Acorn System 1 to 5

Acorn's first computers, Eurocards in a rack: the System 1 with its keypad and eight digits, and the Systems 2 to 5 with
a keyboard and a screen. See [`docs/acornsys.md`](../../../docs/acornsys.md) for the machines, settings, media, firmware,
tests and open items.

Vitrine's own source, written from Acorn's manuals and circuit diagrams and from the ROMs, with MAME's `acrnsys1.cpp`
and `acrnsys2.cpp` read for how the cards are addressed; no code is ported.

| File | What it holds |
|---|---|
| `acornsys.cpp/.h` | The `Core` with its services, settings, media, firmware and factory |
| `machine.cpp/.h` | The models' memory maps, the cards' chips, the cassette interface, the display and the monitor |
| `keyboard.cpp/.h` | The System 1's keypad, and the ASCII keyboard with its encoder |
| `front_panel.cpp/.h` | The System 1's picture: its keypad and display as they look |

Shared parts: `devices/cpu/m6502`, `devices/io/ins8154`, `devices/io/via6522`, `devices/video/crtc6845`,
`devices/video/saa5050`, `devices/storage/floppy` (the 8271) and the tape formats.
