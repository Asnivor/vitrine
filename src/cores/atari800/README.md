<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 8-bit

The Atari 8-bit core covers the 400, 800, 1200XL, 600XL, 800XL, 65XE, 130XE, 800XE and XE Game System, in
NTSC and PAL configurations. See [`docs/atari800.md`](../../../docs/atari800.md) for models, hardware, settings,
firmware, media, tests and open items.

## Where it comes from

The core's own Vitrine files and wrappers are GPL-3.0-or-later. Specific implementations derive facts from
Altirra and atari800: cartridge banking and data, DCM/ATX disk images, GTIA colour/palette data, POKEY
tables and disk/SIO mechanics. Those source headers and the corresponding `THIRD-PARTY-NOTICES.md` rows state
GPL-2.0-or-later for the ported code, with Vitrine modifications under GPL-3.0-or-later.

| File | What it holds |
|---|---|
| `atari800.cpp/.h` | Core factory, settings, model selection, controllers and services. |
| `bus_timing.h` | How ANTIC's and POKEY's lines reach the processor, cycle by cycle; the 5200 (`../atari5200`) has it too. |
| `screen.cpp/.h` | GTIA's picture as the chosen display shows it; the 5200's too. |
| `cartridge.cpp/.h` | Cartridge banking schemes and CAR-format cartridge identities. |
| `keyboard.h`, `osk.cpp/.h` | Keyboard and on-screen keyboard controls. |
| `machine.cpp/.h` | CPU/bus, memory, PIA, ANTIC/GTIA and frame wiring. |
| `palette.cpp/.h` | GTIA/atari800 palette generation and NTSC/PAL colour choices. |
| `program.cpp/.h` | Program loading and host media integration. |
| `sio.cpp/.h`, `tape.cpp/.h` | SIO disk drives and cassette implementation. |
| `tests/` | Catch2 boot, media, Acid800 and determinism tests. |

It uses M6502 and disassembly, ANTIC, GTIA, POKEY, MC6821, the TV decoder, tape deck/formats and the
band-limited synth from `src/devices/`.
