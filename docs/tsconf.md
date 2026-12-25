<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Evolution with the TS-Configuration

NedoPC's ZX Evolution (a Pentagon with a real Z80 round an FPGA, 2009 on) with the TS-Configuration that TS-Labs wrote for
the FPGA in 2011, core id `tsconf`.

## 1. Status

Seen to work with the ROM of 28 July 2024 (2026-12-25):

- **25 `.spg` programs**: the games Digger, Lirus, PacPack, Tetris and COPTER, demos (Mustang, Zen Loops, Carousel,
  Space Invaders vs Mario) and the examples of the EVO SDK. They start in under a second.
- **TR-DOS 5.04T**, whose disks start by themselves.
- **An SD card** with Wild Commander, which starts games from its lists.
- **Tapes**, with 48 BASIC (Colony).
- **The ROM's own setup screen.**

## 2. The machine

- **Processor:** a Z80 at 3.5, 7 or 14 MHz. At 14 MHz each read from RAM costs two cycles more, unless the word is in the
  cache of 256 words.
- **Memory:** 4 MB in 16K pages, any of them in any of the four windows, and 512K of ROM, of which 64K is used.
- **Picture:** 256x192 to 360x288. One plane is a Spectrum screen, 16 or 256 colours, or text of 80 columns or more; over it lie two
  planes of tiles and 85 sprites in three layers. 256 colours of 32768.
- **DMA:** copies, fills, copies with a colour left out or by addition, and writes the palette and the sprites or serves the
  SD card, two bytes at a time.
- **Interrupts:** from a chosen place of the frame, from each line and from the DMA's end, each with its own vector.
- **Sound:** a YM2149, an 8-bit DAC and the beeper.
- **Storage:** an SD card, a Beta 128 disk interface, a tape socket.
- **A microcontroller** looks after the PC keyboard, the mouse and the clock.

## 3. The hardware, as emulated

- The clock counts 28 MHz: 320 lines of 1792, or 48.8 frames a second.
- Most of the picture's registers take effect at the next line.
- **The clock** starts at noon on 28 July 2024. Its battery's memory is kept, and is where the ROM keeps its settings. A new
  battery begins with the ROM's own choices, so that the setup screen doesn't open by itself.
- **The keyboard** presses the Spectrum's keys as the microcontroller does: Symbol Shift is the right Shift, and the
  backslash is Extend Mode. Programs can also read the PC's own codes.
- **A `.spg` program** starts after 45 frames of 48 BASIC, whose variables some of them use. It goes on starting that way after
  a reset until it is taken out.
- **Drives that a program plays the part of** (the microcontroller's or Wild Commander's mounted images) work through page FFh.

## 4. Using it

- **Left Shift held** at power-on or reset starts `boot.$C` from the SD card, which has to be FAT32. Vitrine holds it for a card that is
  run from the shelf.
- **Right Shift held** opens the ROM's setup, where the speed, the paging and what a reset starts are chosen. Its "F12 - exit"
  is a reset: use Vitrine's Reset. Each change is saved at once.
- **From TR-DOS**, `RETURN` (the Y key) goes to 48 BASIC, and `RANDOMIZE USR 0` then takes TR-DOS's variables out, which many
  tapes need. Vitrine types both for a tape.

## 5. Firmware

| Id | What it is |
|---|---|
| `tsconf.bios2024` | the ROM of 28 July 2024 (required) |
| `tsconf.bios` | the ROM of December 2021 (optional, setting `bios`) |

Neither may be shipped: they have Sinclair's and TR-DOS's code in them, and TS-Labs' repository has no licence.

## 6. Open

- The copper and the other additions of the later EvoMAX3 board: no program for them was found.
- The IDE hard disk, the serial ports, the General Sound card and the FT812 graphics chip.
- The mouse's wheel.
- The board's other configuration, NedoPC's own BaseConf.
- `.spg` 1.1 files aren't tried: every one found is 1.0.

## 7. Sources

TS-Labs' [documents](https://github.com/tslabs/zx-evo/tree/master/pentevo/docs/TSconf), and MAME's `src/mame/sinclair/evo/tsconf*.cpp`
(BSD-3-Clause), from which parts are ported. TS-Labs' repository has no licence, so nothing is copied from it.
