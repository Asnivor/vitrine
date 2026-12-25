# The TRS-80 Model II and Model 12 core (`trs80m2`)

**Status (2026-12-24):** working. Both models start TRSDOS 2.0a and run BASIC from it, start CP/M 2.2 (Pickles & Trout) and
LS-DOS 6.3.1 from DMK dumps, single and double sided. A savestate from the middle of a disk's start replays the same on both,
and `verify-determinism` passes. Our own test ROM (`tests/roms/trs80m2`) checks the memory and its pages, the interrupts, the
DMA, every character and every key without Tandy's ROMs; it has no disk in it, and only looks at the serial chip's status.

Tandy's business machines. They share a name with the Model I and nothing else.

| `model` | Machine | RAM | Disk controller | Screen | Sound |
|---|---|---|---|---|---|
| `model2` (default) | Model II, 1979: cards on a bus | 32K, 64K (default) or 128K | FD1791 | white | none |
| `model12` | Model 12, 1983: one board | 64K, 80K (default) or 128K | FD2793 | green | a beeper, 1558 Hz |

The Model 16 (a Model II or 12 with a 68000 beside the Z80, for Xenix) isn't here: see the open items. With its 68000
idle it is a Model II, so its TRSDOS-II disks start here.

## The hardware as emulated

- **Processor.** A Z80A at 4 MHz. The Model 12 adds a wait to each opcode fetch.
- **Memory.** All of it is RAM. The boot ROM (2K) lies over the start until a write to port F9 puts it away; writes go to
  the RAM under it. The upper 32K is one of sixteen pages (port FF, bits 0 to 3), and the picture's 2K lies over its end
  when bit 7 is set. The Model 12 can put the page in the lower half instead (ports A8 and A9).
- **Picture.** A 6845 with 80 or 40 characters by 24 rows, each 8 by 10 dots; bit 7 of a character reverses it.
- **Keyboard.** A box of its own that sends a character for each key: SHIFT, CTRL, CAPS, LOCK and REPEAT stay inside it.
  The characters are from the TRSDOS manual's table. Nothing repeats unless REPEAT is held too.
- **Disks.** Two 8-inch drives that always turn, single or double sided, FM and MFM (track 0 is FM). The Z80 DMA moves
  each byte. The controller interrupts through the PIO.
- **Clock.** The video card interrupts 30 times a second, on the NMI, when bit 5 of port FF allows it.
- **Serial.** The SIO sends at the rates the CTC gives it, to nothing: both ports are unconnected.
- **Printer.** On the PIO's port B, captured as every core's is.

## Media

`disk1` and `disk2` take ImageDisk (`.imd`), DMK, Teledisk and HxC images. A disk that was written is saved as ImageDisk.

| Disk | What to type |
|---|---|
| TRSDOS 1.2 and 2.0 (Scripsit, Profile, BASIC) | CAPS, as it knows commands in capitals only; the date as `MM/DD/YYYY` and ENTER, ENTER for the time, then a program's name: `BASIC` |
| TRSDOS-II 4.2 (a Model 16 disk) | The same, on a Model 12 with `memory` at 80: it needs page 15, and hangs without it |
| CP/M (Pickles & Trout) | `EX` and ENTER to leave its menu, then a program's name |
| LS-DOS 6.3.1 | The date as `MM/DD/YY` and ENTER, then a program's name |

## Settings

`memory`, `rom` (the Model II's five known boot ROMs) and `printer` are sync settings; `volume` is cosmetic. The host's
keys: Page Up and Page Down are F1 and F2, Insert is HOLD, End is BREAK, Home is LOCK, and the right Alt is REPEAT.

## Firmware

See [firmware.md](firmware.md). Version 4 of the boot ROM (SHA-1 `2fb31bee2b74bf0fd00de54c0173fba0bbaf928f`), the Model
12's usual one, isn't in the set at hand, so the Model 12 has version 5.

## Open items

- The Model 16's 68000, its memory board and Xenix, which needs the 8-inch hard disk too.
- The hard disk controller (ports C0 to CF): the boot ROM looks for it, finds nothing and goes on.
- The waits when the processor reads or writes the picture.
- Drives 2 and 3, the expansion bay.

## Sources

The TRSDOS reference manual and the Model II operation manual (Tandy), the boot ROMs, and MAME's `trs80m2` driver
(BSD-3-Clause, Curt Coder) for how the boards are wired.
