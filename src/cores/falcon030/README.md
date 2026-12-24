<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari Falcon030

Atari's last computer, of 1992. See [`docs/falcon030.md`](../../../docs/falcon030.md) for the machine, its timing, the
media, the firmware, the software tried and what is left out.

| File | What it holds |
|---|---|
| `falcon030.cpp/.h` | The board: the memory map, the processor's waits, interrupts, settings, services, factory. |
| `videl.cpp/.h` | The Videl: its raster, its modes on each monitor and its palettes. |
| `crossbar.cpp/.h` | The matrix between the DMA, the DSP and the codec, the codec, and the mixer. |
| `falcon_scsi.cpp/.h` | The NCR 5380 behind the floppy's DMA chip. |
| `pads.cpp/.h` | The two enhanced joystick ports. |
| `storage.cpp/.h` | The media slots: floppies, the cartridge, IDE and SCSI disks. |
| `firmware.cpp/.h` | TOS 4 and EmuTOS. |
| `tests/` | Tests, some with EmuTOS, which is in the tree, and some with local firmware. |

`videl` and `crossbar` follow Hatari's `videl.c` and `crossbar.c` for what the registers do (GPL-2.0-or-later); the raster
in clocks and the codec's filter are Vitrine's own. The clock, the NVRAM and EmuTOS come from
[`src/cores/atari030`](../atari030); the keyboard, the floppy controller and its DMA chip, the blitter and the ports from
[`src/cores/atarist`](../atarist). The DSP is [`src/devices/cpu/dsp56001`](../../devices/cpu/dsp56001).
