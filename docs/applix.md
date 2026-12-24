# Applix 1616

Core id `applix`: the Applix 1616 of Applix Pty Ltd, Sydney (1986), a 68000 computer sold as a kit, with a multitasking
operating system in ROM.

## 1. Status

Built (2026-12-23):
- **Picture.** 640 x 200 in four colours or 320 x 200 in sixteen, with its border, through a 6845 a program can set.
- **Sound.** The 8-bit converter's two loudspeaker channels.
- **Disks.** The disk card with its own Z80 and 1772: two 3.5-inch drives, read and written.
- **Keyboard**, an XT one, with an on-screen one; joystick; printer.
- **Tape.** WAV and CSW, recording and loading.
- **Services.** Memory domains, registers, 68000 disassembler, tracer and hooks, drive lights, tape panel.

## 2. The hardware as emulated

- **Clock.** The 68000 at 7.5 MHz; a line is 480 cycles and a field 312 lines.
- **Memory.** The board's 512K, after an expansion of 1, 2 or 4 MB if there is one, and ROM at &500000. After a reset the
  ROM is everywhere until the first write. An address nothing answers ends in a bus error after about 100 us, by which
  the ROM finds what is fitted.
- **Waits.** The picture has the board's RAM for the first half of every four cycles. The 6522 and 6845 answer with the
  68000's E clock.
- **Sound.** One converter whose output goes to one of four channels, each of which holds its level. The same converter
  measures the joystick's voltages.
- **Disk card.** A Z80H at 8 MHz with 32K of ROM and 72K of RAM, a WD1772, and a byte each way to the 68000. Its program
  waits for the drive's ready line before it writes.
- **Serial ports.** The 8530 is there, with nothing connected.

## 3. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `rom` | sync | `4.5a` | The system's version |
| `expansion` | sync | 0 | Megabytes |
| `volume`, `tape_volume` | cosmetic | 100, 0 | |

## 5. Media

| Slot | Files |
|---|---|
| Disk 1, Disk 2 | `.raw` (800K, sectors), `.dsk`; written back as DSK |
| Tape | `.wav`, `.csw` |

A disk in drive 1 starts by itself. Without one the system looks for it for about half a minute and then gives its
prompt, `/rd>`, on the RAM disk. `dir`, `cd /f0` (drive 1), `help`; a program is started by its name. On tape, `tsave name` and `tload`.

## 6. Checked with

| | Result |
|---|---|
| Every system ROM, every size of memory | Start |
| MAME's software list's disk (`applix_001.raw`), the only one found | Boots, loads its drivers, runs its start-up file |
| `tsave` and `tload` | A file goes to tape and comes back |

Tests: `[applix]` (`src/cores/applix/tests/`).

## 7. Not done

- **The hard disk** on the card's SCSI port, the serial ports' other ends, the mouse.
- **Software.** One disk is all that was found; what its start-up file asks for (`games/display/signon`) isn't on it.
- **A model card**: no free photograph was found.

## 8. References

- Applix's manuals (psiphi.server101.com/applix): the hardware, the timing, the disk card.
- MAME `src/mame/applix/applix.cpp` (BSD-3-Clause, Robbbert): the connections. MAME reads the drive's ready line as high,
  which stops the card's writing.
