<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# LSI Octopus

The business machine of 1984 from LSI Computers of Woking, core id `octopus`. Its 8088 and its Z80 have one bus in turn, so
newer systems can run the older CP/M programs.

## 1. Status

Seen to work with ROM 18B and the 12 disks that MAME lists (2026-12-25):

- **The ROM's own tests** pass, with and without a hard disk.
- **MS-DOS 2.11**, **Concurrent DOS 4.1 and 5.2** (which need 512K) and **CP/M-86/80 Plus** (Concurrent CP/M-86 2.0, on the
  diagnostics disk) start and take commands.
- **On the Z80:** LSI's `TESTUNE.COM` plays its tune under CP/M-86/80 Plus.
- **Printing**, with Control+P or to the printer from a program.
- **Smooth scrolling and 132 columns**, with LSI's `TEST80` and `TEST132`.
- **The hard disk:** formatted, partitioned, given Concurrent DOS 4.1 and started from with no floppy disk.
- **LSI's diagnostics:** M5DIAG's tests of the clock, the letters and the floppy disk's DMA pass.

## 2. The machine

- **Processors:** an 8088 at 8 MHz and a Z80B at 6 MHz. The 8088 gives the bus away at port 28h, and an interrupt, or
  the Z80 itself, gives it back. The Z80 sees any one 64K of the memory and has no ports.
- **Memory:** 128K or 256K on the main board and up to 768K with boards, and 16K of ROM.
- **Display:** an SCN2674 with 4K of characters and 4K of attributes to itself, 25 rows of 80 or 132 characters in 8
  colours. The shapes of the letters are in memory that the processor writes.
- **Sound:** a beeper, from a timer channel.
- **Storage:** two 5.25-inch drives on an FD1793, or one and a hard disk on a Xebec S1410 (a SASI bus).
- **Serial and parallel:** a keyboard with its own processor, two serial ports, a parallel printer port, and a clock with a
  battery.

## 3. The hardware, as emulated

- **What the switches say** follows the settings: the drives' kind and number, the hard disk's size and the monitor's kind.
  LSI's systems know a hard disk only beside **one** floppy disk drive, whose place in the case it takes.
- **The monitor's kind** changes what the attributes mean: colours on a colour one; blank, underlined, bright and
  reversed letters on a monochrome one.
- **The clock** starts at 09:00 on 1 January 1985. Its battery's memory is kept.
- **The hard disk's image** is of 512-byte sectors, 17 to a track. A new one has to be as long as the disk that is chosen:
  5M is 321 cylinders and 2 heads (5,587,968 bytes), 10M 321 and 4 (11,175,936), 20M 321 and 8 (22,351,872),
  40M 640 and 8 (44,564,480).

### To set up a hard disk

1. Choose its size, insert an empty image (all zeros) of that length, and start from the diagnostics disk.
2. `WDFORMAT`, then `F`, and answer its questions. It took 17 minutes for 10M; LSI's own estimate is 20.
3. Start Concurrent DOS 4.1 from its floppy (512K). `C:`, then `FORMAT A:/T` writes the loader to the hard disk.
4. `PIP A:=C:*.*[R]` copies the system.

The diagnostics disk's own loader can't be transferred: its dump lacks a sector of that track.

## 4. Controls

The keys by their legends, `Reset` and `Power`. F1 to F12 are left Alt and the number row, F13 to F24 right Alt and the
number row, as the PC's function keys are Vitrine's. The on-screen keyboard shows them all.

## 5. Settings

- `memory`: 128, 256 (standard), 512 or 768. Concurrent DOS needs 512.
- `drives`: 400K (standard) or 800K. All the known disks are of the 400K kind.
- `hard_disk`: none (standard), 5, 10, 20 or 40.
- `display`: the colour or the monochrome monitor socket. `monitor` is what the picture is shown on.
- `volume`.

## 6. Media

- **Floppy disks:** 40 tracks, 2 sides, 5 sectors of 1024 bytes for LSI's own systems, and MS-DOS's formats.
- **Starting:** a floppy disk starts by itself. With a hard disk fitted the ROM asks which to load from, and Vitrine
  answers: W for a hard disk that is inserted, F for a floppy disk.

## 7. Firmware

`octopus.rom`, version 18B (16K, SHA-1 `41b8729c4c9074914fd4ea181c8b6d4805ee2b93`). It may not be redistributed. MAME's `octopus`
set has it.

## 8. Open items

- The graphics card (its own ROM is in MAME's set, its hardware isn't documented), the IBM-compatibility board, the network, the
  8087, a second hard disk and the tape streamer.
- Nothing is connected to the serial ports.
- What the second half of the letters' memory does isn't in the manual, and what the switches' three spare bits read isn't known.
- The keys' repeat is the software's. The beeper has been measured, not compared by ear.
- `UTEST` 0.2 is for an earlier board with the disk controller elsewhere, so its floppy disk test fails.
- No photograph with a free licence has been found, so its card has none.

## 9. Sources

- [LSI Octopus Technical Manual, December
  1984](https://archive.decromancer.ca/bitsavers.org/pdf/lsiComputers/901133_LSI_Octopus_Technical_Manual_Dec84.pdf): the ports, the display, the
  keyboard's codes, the switches.
- [MAME's octopus.cpp](https://github.com/mamedev/mame/blob/master/src/mame/lsi/octopus.cpp) (Barry Rodewald, BSD-3-Clause): where the
  processors, chips and ports are.
- ROM 18B itself, for the clock chip's mode, the 8255A's lines and the hard disk's commands.
