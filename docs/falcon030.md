<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari Falcon030

**Status, 24 December 2026.** Built and being tested. EmuTOS reaches its desktop on each of the four monitors, and TOS
4.00, 4.01, 4.02 and 4.04 on VGA. Demos and games run from an IDE disk with true colour, overscan and DSP music: EKO
System, R.U.Exp, ESC4KTRO, 3K, Left Donut, Zhoongui, Underscore, Sonolumineszenz, Papa Was, Silicon, Dream Dimension,
Bugger, Bunion Canyon, Raiden and Steel Talons among them; Bugger from a SCSI disk too. ATS 1.1 stays black after its first
dialog. TOS's test of 14 MB ends 40 to 60 seconds after power-on without a key pressed; how long a real one takes is not known here.

`falcon030` is a core of its own beside [`atarist`](atarist.md) and [`atari030`](atari030.md), with parts of both. The reasons are
in [atari030.md](atari030.md).

| Model | Processors | RAM | System ROM |
|---|---|---|---|
| `falcon030` | 68030, 16 MHz, with an optional 68882; DSP56001, 32 MHz | 1, 4 or 14 MB | 4.00, 4.01, 4.02, 4.04, EmuTOS 1.4 |

## Running the machine

- **TOS** (`rom`): Atari's have every language in them, chosen by the settings memory; EmuTOS is in the tree, a file to a
  language.
- **Monitor** (`monitor`): RGB, VGA, television or SM124. The machine reads which is plugged in and offers other modes for
  each, and many games and demos want one of them: try the other where a picture is missing.
- **Memory** (`ram`): 14 MB as standard, since many later programs want it.
- **Coprocessor** (`fpu`): the socket was empty in the shop. A program that needs a 68882 stops without it.
- Port 0 takes the mouse or a second joystick, port 1 the first joystick. The two enhanced ports take pads with a keypad,
  as on the STE.

### Media

| Slot | What it takes |
|---|---|
| `drive_a`, `drive_b` | 3.5-inch floppies to 1.44 MB: ST, MSA, DIM, STX, IPF, SCP, HFE. Drive A also takes a program alone (`.prg`, `.tos`), on a disc made for it with the program in its AUTO folder |
| `cartridge` | to 128 KB (`.rom`, `.bin`, `.stc`) |
| `ide_disk`, `ide_disk_2` | IDE disks, raw images or HDF. Images made on a PC and those with each pair of bytes turned round, as the Falcon writes them, are told apart by the partition table |
| `scsi_disk`, `scsi_disk_2` | SCSI disks 0 and 1 |

EmuTOS reads hard disks by itself. Atari's TOS loads a driver from the disk, so the image must have one. Vitrine has none of
its own, and no host folder as a drive.

Nothing has to be typed: TOS runs what is in the disk's AUTO folder, and the rest starts from the desktop.

## Hardware and timing

Everything counts one clock of 32.084988 MHz. The DSP makes an instruction cycle of two of them; the processor's clock is
two, or four when a program slows it to 8 MHz.

- **Processor**: Moira's 68030 on a bus of 16 bits and 24 address lines, so every longword is two cycles and an instruction
  from memory costs more than on the TT. It waits while the Videl, the blitter or a DMA channel has the memory. *The waits,
  and what the Videl takes, are estimates from the memory's page mode.*
- **Videl** (`videl`): the raster comes from its registers alone, so any mode a program sets has its own size, borders and
  rate: ST, STE, 2, 4, 16 and 256 colours, and true colour in 16 bits, with doubled and interlaced lines. RGB and television
  pictures are placed by the time since the sync, as a monitor does; VGA pictures are centred. A line is drawn at its start.
- **DSP56001** ([`src/devices/cpu/dsp56001`](../src/devices/cpu/dsp56001/README.md)): the whole instruction set with its
  cycle counts, the host port and the serial port, in step with the processor.
- **Crossbar** (`crossbar`): four sources (the DMA's playback, the DSP, the codec's input, the external port) to four
  receivers, with the rates of the 25.175 MHz clock and the STE's, handshake with the DSP, record and play. The codec plays
  through a band-limited filter at the rate set; at a rate it hasn't got, it is silent, as the chip is.
- **IDE** at F00000, **SCSI** behind the floppy's DMA chip, all on one interrupt line.
- **Interrupts**: the MFP and the DSP on level 6, the Z8530 on 5, the blanks on 4 and 2.

## Open items

- The microphone and the external DSP port have nothing plugged in: they give silence.
- The memory's waits are unmeasured.
- The Z8530 has nothing plugged into it.
- Changes to the Videl's registers in the middle of a line count from the next.

## Sources and licences

| Source | Licence | Use |
|---|---|---|
| Hatari 2.6.1 `src/falcon/dsp_core.c`, `dsp_cpu.c`, `videl.c`, `crossbar.c` | GPL-2.0-or-later (each file's header) | ported in part: see each file's `Derived from:` |
| Hatari 2.6.1 `ide.c`, `ncr5380.c`, `fdc.c`, `joy.c`, `psg.c`, `stMemory.c`, `ioMemTabFalcon.c` | GPL-2.0-or-later | what the registers do. `src/cpu/` was not opened |
| EmuTOS 1.4 source | GPL-2.0-or-later | the Videl's values for each mode |
| MAME `atarist.cpp` | BSD-3-Clause | the ROMs' checksums |
| Motorola's DSP56000 Family Manual, Atari's Falcon030 Service Guide | manuals | the DSP's timing, the memory map |
