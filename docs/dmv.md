# NCR Decision Mate V (`dmv`)

## Status

**Runs CP/M-80 and CP/M-86; MS-DOS starts** (2026-12-26, build of 5f8d3af, run with `vitrine-cli`).

- **CP/M-80 2.2** starts from MAME's system disks on both boards with their own ROMs (M.06.00 and C.07.00), and DIR lists the
  disk: looked at, and the same as the photograph of the real machine's screen. 8 times real time.
- **With the K230**, CP/M-86 1.1 starts ("512K Byte Memory") and answers DIR, and MS-DOS 2.11 tests its 512K, greets its owner
  and asks its first questions (NCR's master disk leads through a backup copy and gives no prompt of its own accord). The
  first build lost characters there, because the uPD7220 drew only during the vertical blank; see below.
- **Our test ROM** passes on all four of its cases: memory, banks, the picture's time (2710h of the 500 kHz), DMA, the motors'
  timer, the disk controller, the seven bands, the 8088 and all hundred keys.
- Sound: 100 frames give 2.000 s.
- **Ladder** (Yahoo Software, from MAME's games disk) starts to its menu, set up for the Decision Mate V's terminal.
  `tgdemo/80tgraf.td0` and `starbrst` are not system disks and want one in drive A first: not tried further.

## The machine

NCR's Decision Mate V (1983) is a computer with its screen and two 5.25-inch drives in one case, and a separate keyboard. The
main board has a Z80A at 4 MHz and 64K. Seven slots at the back take modules: memory in slot 1 (64K, 192K or 448K more), a
second processor in slot 7 (an 8088, later a 68008), and interfaces in the others.

| Part | As emulated |
|---|---|
| Processor | Z80A, 4 MHz (24 MHz / 6). No interrupt on the main board is wired to it: programs ask port 13 |
| 16-bit module | K230: an 8088 at 5 MHz with 4K of ROM and no interrupt controller. A write to ports D0-D7 passes the machine from one processor to the other; the one that waits keeps its registers |
| Memory | 64K, and 64K, 192K or 448K in slot 1. Ports E0-E7 choose which 64K the Z80 has; the 8088 has all of them in a row, and its ROM from 80000 up. The ROM lies over the first 8K while it is in (ports 10 and 11) |
| Video | uPD7220 with 32K (monochrome) or three planes of 32K (colour). Text of 80 columns, a character a word with its attributes, from a ROM of 128 shapes of 8 by 16; graphics of 640 by 400 |
| Sound | a loudspeaker on a pin of the keyboard controller |
| Keyboard | an 8741 in the keyboard and another on the main board (ports 40 and 41), on one wire. Both run their own ROMs |
| Disks | uPD765 (ports 50 and 51) with an 8237 (channel 3); 40 tracks, two sides, 8 or 9 sectors of 512 bytes. The motors are started by port 14 and stopped by counter 0 of the 8253, 838 pictures later |
| Timer | 8253: counter 0 the motors, counter 2 at 500 kHz for a module's interrupt |

### Ports

`00` the eight lamps; `10` ROM out, `11` ROM in (read or written); `12` the floppy controller's TC; `13` status (0: motors off,
1: no 16-bit processor, 2: drive A ready, 3: the floppy controller's interrupt, 7: index); `14` motors on; `20-2F` 8237;
`40-41` the keyboard's 8741; `50-51` uPD765; `80-83` 8253; `A0-A1` uPD7220; `D0-D7` the other processor; `E0-E7` the bank.
The slots' ports are `30-3F`, `60-7F`, `B0-CF`.

## What was decided, and what isn't known

- **The picture's timing.** The board's dot clock isn't in the documents read so far. The monitor is given 50 pictures a second,
  which the 8253's motor counter is clocked by, and the lines the uPD7220 is set to share them evenly. The uPD7220's own clock
  is two to each word of a line, whatever that makes in MHz: the ROM tells the chip to draw outside the picture only, and with
  a clock that didn't fit the lines (2.5 MHz at first, MAME's guess) it found time for that in the vertical blank alone.
- **The uPD7220's DMA requests** (channel 2 of the 8237) aren't modelled: the shared chip has none.
- **The index hole** on bit 7 of port 13 is driven; MAME leaves it low.
- **The keyboard's rows** are those of a photograph on Wikimedia Commons (`NCR-Decision-Mate-V--Museum-Enter-6094763.jpg`):
  fifteen function keys over the typewriter's keys, five over the numeric pad, and the cursor's keys in the pad's top row.
- Monochrome and colour boards each need their own ROM ("M" or "C" before the version), and the setting takes the right one.
- **Function keys** have no keys of the PC's keyboard by default, since those are Vitrine's own; the on-screen keyboard has them.

## Firmware

| Id | File | SHA-1 | |
|---|---|---|---|
| `dmv.rom-c07` | `dmv_mb_rom_33610.bin` | `0c7dd37704db4799e340cc836f887cd543e5c964` | required: the colour board's, C.07.00 |
| `dmv.font` | `76161.bin` | `20ff4fc48e55eaf5131f6573fff93e7f97d2f45d` | required |
| `dmv.controller` | `dmv_mb_8741_32678.bin` | `2c8251d6c8df9f507e11bf920869657f4d074db1` | required: the main board's 8741 |
| `dmv.keyboard` | `dmv_kbmcu.bin` | `ed09048ef03c602dba17ad6fcfe125c082c9bb17` | required: the keyboard's 8741. **Not here yet** |
| `dmv.rom-c06` | `dmv_mb_rom_32838.bin` | `e3a05e43aa1b09f0a857b8d54b00bcd321215bf6` | C.06.00 |
| `dmv.rom-m07` | `dmv_mb_rom_33609.bin` | `57bef9cc6379dea5730bc1477e8896508e00a349` | the monochrome board's, M.07.00 |
| `dmv.rom-m06` | `dmv_mb_rom_32676.bin` | `8d5dd9c1e66c96fcca271b6f673d6a0e784acb33` | M.06.00 |
| `dmv.k230` | `dmv_int_8088_32167.bin` | `4f50ef25008851ae6f0c670f19d63f4e61249581` | the 8088 module. **Not here yet** |

M.05.00 (`dmv_mb_rom_32664.bin`, with the 8741 `dmv_mb_8741_32121.bin`) is not offered.

## Settings

Sync: `video` (colour, mono), `rom` (07, 06), `memory` (64, 128, 256, 512), `processor` (none, k230).
Cosmetic: `phosphor` (Green, White, Amber, for the monochrome board), `speaker_volume`.

## Media

Two drives (`disk1`, `disk2`): TD0, IMD, CopyQM (`.cqm`, `.cqi`), plain images of 320K and 360K, HFE, SCP, D88. A disk that the
machine wrote to is saved as IMD. A system disk in drive A starts by itself.

MAME's software list has 81 titles (local: `tests/data/local/x86b/dmv/disks`). CP/M-80 needs nothing but the main board;
CP/M-86 and MS-DOS need the K230.

The media tool doesn't list the files on the machine's CP/M disks yet: its disk parameters haven't been read out of the BIOS.

## Tests

`src/cores/dmv/tests/dmv_tests.cpp` (local firmware and disks): the ROM's message without a disk on both boards, CP/M-80 to its
prompt and DIR, every key at the prompt, a second system disk, determinism with a savestate halfway, the controls.

## Open items

- MS-DOS past its backup questions (it wants a second, blank disk), and GW-BASIC.
- Games and the graphics programs of the software list (DR Graph, the GSX test) haven't been looked at.
- The other modules: K210 (printer), K211-K213 and K801 (RS-232), K803 (clock), K806 (mouse), K012 (hard disk), K235 (8088 or V20
  with an interrupt controller), K234 (68008, for CP/M-68K).

## References

- MAME `src/mame/ncr/dmv.cpp`, `dmv_keyb.cpp`, `src/devices/bus/dmv/*` (BSD-3-Clause, Sandro Ronco): ported, see
  `THIRD-PARTY-NOTICES.md`.
- The ROM itself: how it programs the 8253 (control word 3A, count 0346) and waits on port 13.
