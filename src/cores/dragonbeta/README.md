<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Dragon Beta

The Dragon Beta, or Dragon 128: Dragon Data's last machine, of which only prototypes were made. See
[`docs/dragonbeta.md`](../../../docs/dragonbeta.md) for the hardware, what is known from where, and what is left.

## Where it comes from

The memory map, the page registers, the PIAs' wiring, the key matrix and the text's attributes are from MAME's
`src/mame/dragon/dgn_beta*.cpp` (Nathan Woods, BSD-3-Clause: `THIRD-PARTY-NOTICES.md`). The clocks, the graphics, the
serial port's place, the printer's handshake and the first track's density are from the boot ROM, OS-9's modules and
Dragon Data's own source on its disks.

| File | What it holds |
|---|---|
| `dragonbeta.cpp/.h` | The core: settings, controller, firmware, the two drives and the services |
| `keyboard.cpp/.h` | The key matrix, and the on-screen keyboard |
| `machine.cpp/.h` | The two processors, the memory map, the registers, the picture and the sound |
| `tests/` | The picture without the ROMs; OS-9 with them (local) |

From `src/devices/`: the M6809, the MC6821, the MOS 6551, the 6845, the WD1772 as a WD2797, the floppy drives and the
band-limited synth.
