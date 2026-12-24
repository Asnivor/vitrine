<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari TT030

Atari's 68030 workstation of 1990. See [`docs/atari030.md`](../../../docs/atari030.md) for the machine, its timing, the
media, the firmware, the software tried and what is left out.

| File | What it holds |
|---|---|
| `atari030.cpp/.h` | The board: the memory map, the processor's waits, interrupts, settings, services, factory. |
| `clocks.h` | The crystal and what is divided from it, which the Falcon shares. |
| `tt_video.cpp/.h` | The TT's shifter: its raster, its modes and its palettes. |
| `tt_scsi.cpp/.h` | The NCR 5380 and the DMA of its own. |
| `nvram.cpp/.h` | The MC146818 clock and the settings TOS keeps in it, which the Falcon shares. |
| `storage.cpp/.h` | The media slots: floppies, the cartridge, ACSI and SCSI disks. |
| `firmware.cpp/.h` | TOS 3 and EmuTOS. |
| `tests/` | Tests, some with EmuTOS, which is in the tree, and some with local firmware. |

The keyboard, the floppy controller and its DMA chip, the ACSI port, the DMA sound, the MIDI and parallel ports and the
System Control Unit are the parts in [`src/cores/atarist`](../atarist). The 68030 is Moira, the MFPs, the ACIAs, the
Z8530, the YM2149, the SCSI bus and the hard disk images are in `src/devices/`.
