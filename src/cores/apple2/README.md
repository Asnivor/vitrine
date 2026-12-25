<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple II

The Apple II core covers the Apple II, II Plus, IIe, enhanced IIe and IIc families, the
Laser 128s and the Pravetz 82 and 8M. See
[`docs/apple2.md`](../../../docs/apple2.md) for machines, hardware, settings, firmware, media, tests and open
items.

## Where it comes from

`ports.h` and `laser128.h` are derived from MAME's `src/mame/apple/apple2e.cpp` and `src/devices/bus/a2bus/laser128.cpp`
(BSD-3-Clause; see `THIRD-PARTY-NOTICES.md`). The other files are Vitrine's own.

| File | What it holds |
|---|---|
| `apple2.cpp/.h` | Core factory, Apple II models and banks, controllers, media, frame loop and services. |
| `cassette.h` | Tape interface declarations. |
| `clones.h` | The memory map and registers of the China Education Computers and the later Franklins. |
| `clone_keyboards.h` | The TK3000's and Unitron's keyboards, each with its processor and program. |
| `clone_keys.h` | The keys of the machines whose keyboards aren't Apple's. |
| `clone_roms.h`, `firmware_types.h` | Those machines' ROMs, and the list of models. |
| `firmware.h` | Declared Apple II firmware and ROM identities. |
| `keyboard.h` | Apple II keyboard matrix and control names. |
| `laser128.h` | The Laser 128's keyboard processor, slot firmware, speeds and clock. |
| `ports.h` | The IIc's and Laser 128's mouse, serial ports and memory expansion. |
| `video.h` | Video output state and TV-decoder integration. |
| `tests/` | Catch2 Apple II boot, firmware, media and hardware tests. |

The core uses the M6502, the Z80, the MCS-48, the 6551, the MSM6242, the 6502 disassembler, the Disk II controller, tape deck and tape-format devices,
the band-limited synth and the TV decoder in `src/devices/`.
