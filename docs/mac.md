<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Macintosh

The `mac` core: the first Macintoshes, built round one 68000 and a handful of chips that software drives directly.

| Model | RAM | ROM | Drives | Keyboard | SCSI |
|---|---|---|---|---|---|
| `128k` | 128 KB | 64 KB, first | 400K | M0110 | no |
| `512k` | 512 KB | 64 KB, second | 400K | M0110 | no |
| `512ke` | 512 KB | 128 KB | 800K | M0110 | no |
| `plus` | 1, 2, 2.5 or 4 MB | 128 KB (three revisions) | 800K | M0110A | yes |

## Memory map

| Address | What |
|---|---|
| 000000-3FFFFF | RAM, repeated; the ROM while the overlay is on (from reset until the ROM turns it off) |
| 400000-4FFFFF | ROM. On the Plus only where A17 is low, by which its own program knows that the board has SCSI |
| 580000-5FFFFF | Plus: the NCR 5380. The register is A4-A6; A9 makes the access a DMA transfer |
| 600000-7FFFFF | RAM, for use while the overlay is on |
| 800000-9FFFFF | SCC, reads (even addresses). A1 is the channel (1: A), A2 data or control |
| A00000-BFFFFF | SCC, writes (odd addresses) |
| C00000-DFFFFF | IWM (odd addresses). The address is A9-A12 |
| E80000-EFFFFF | VIA (even addresses). The register is A9-A12 |

At the end of RAM are the screen (its end less 5900 hex, or D900 for the other) and the sound buffer (less 300, or
5F00).

## Timing

- The crystal is 15.6672 MHz. The CPU runs at half that, 7.8336 MHz; the VIA from the CPU's E clock, a tenth of it.
- A line is 352 CPU clocks, 256 of them picture. A frame is 370 lines: 28 of blanking, then 342. That is 130,240
  clocks, 60.147 Hz.
- **Memory is shared.** While picture is being shown the processor has four clocks of every eight for RAM. An access
  that comes in the video's turn waits for the next. The last four clocks of every line, blank ones too, fetch the
  sound word. The ROM is never held up.
- An access to the VIA waits for the E clock (10 to 19 clocks in all).
- Interrupts: the VIA at level 1, the SCC at 2, the programmer's switch at 4.

## The chips

| Chip | Where | Notes |
|---|---|---|
| 68000 | Moira | Precise timing, address and bus errors. TAS never writes: the board has no such cycle |
| 6522 VIA | `devices/io/via6522` | With its shift register clocked by the keyboard on CB1 |
| Z8530 SCC | `devices/io/z8530mac` | The mouse's X1 and Y1 are its DCD inputs |
| IWM | `devices/storage/floppy/controllers/iwm` | |
| Sony drives | `devices/storage/floppy/drives/sony35` | |
| 343-0040, 343-0042 clock | `devices/rtc/macrtc` | Parameter RAM is save data. The clock starts at `rtc_start`, never the host's time |
| NCR 5380 | `devices/storage/scsi/ncr5380` | Its interrupt isn't connected on a Plus |
| Keyboard | `cores/mac/keyboard` | Each runs its own microcontroller's ROM (`devices/cpu/mcs48`) |

### Keyboard

Two wires: a clock, which the keyboard always drives, and data. The Macintosh asks by pulling data low. The M0110's
8021 and the M0110A's 8048 run their own programs, so the timings, the self test and the key rollover are theirs.
The M0110's watchdog is there too.

### Mouse

Each axis has two wheels' worth of contacts. One interrupts through the SCC; the VIA then reads the other to learn the
direction. A count at most every ten lines, as a hand could move it.

### Sound

Once a line a byte of the sound buffer loads a counter, whose output is a pulse: low for 255 less the byte in clocks,
then high to the end of the 352. The VIA's PB7 holds it low, and T1 can turn PB7 over by itself, which is the
square-wave driver. The core puts those edges, at their own clocks, through `devices/sound/synth`, then the board's
filters: a 4.9 kHz Sallen-Key low-pass and the amplifier's 3.6 kHz. Three VIA lines switch resistors for the volume.

### Drive speed

The sound word's other byte is a pulse for the 400K drive's motor. The system's program spreads a speed over ten of
them; the core adds a hundred, which gives the speed exactly, and sets the drive when it has seen a new one twice.
The ROM then measures the tachometer, as it does on the real machine. The 800K drives set their own speed.

## Media

| Slot | Takes |
|---|---|
| `drive_a`, `drive_b` | `.dc42`, `.image` (DiskCopy 4.2), `.dsk`, `.img` (raw 400K, 800K), `.moof` |
| `hard_disk` (Plus) | `.hda`, `.img`: a whole SCSI disk with its driver and partition map, at ID 0 |

A disk leaves the drive when the Macintosh ejects it, as on the machine: there is no button. The host's eject is the
paperclip, and the system won't have been told.

## Firmware

None may be distributed: each is Apple's. Local files are in `tests/data/local/firmware/mac/`.

| File | SHA-1 | For |
|---|---|---|
| 342-0220-a.u6d | 2590ff4af5ac0361babdf0dc5da18e2eecad454a | 128K, high bytes |
| 342-0221-a.u8d | 8507932a854bd28196a17785c8b1851cb53eaf64 | 128K, low bytes |
| 342-0220-b.u6d | 101ca6570f5a273e400d1a8bc63e15ee0e94153e | 512K, high |
| 342-0221-b.u8d | 575586109e876cffa4a4d472cb38771aa21b70cb | 512K, low |
| 342-0341-c.u6d | 41317614ac71eb94941e9952f6ea37407e21ffff | 512Ke and Plus, third revision, high |
| 342-0342-b.u8d | 72f658c02bae265e8845899582575fb7c784ee87 | the same, low |
| 342-0341-b.u6d | bf43fa4f5a3dcbbac20f1fe1deedee0895454379 | second revision, high |
| 342-0341-a.u6d | be780580033d914b5035d60b5ebbd66bd1d28a9b | first revision, high |
| 342-0342-a.u8d | 679f529fbfc05f9cc98924c53457d2996dfcb1a7 | first and second revisions, low |
| ip8021h_2173.bin | 32a3b58afb445a8675b12a4de3aec2fa00c99222 | M0110 keyboard |
| 341-0332-a.bin | a80404a122d74721cda13b285c412057c2c78bd7 | M0110A keyboard |

## Sources

- Apple: *Inside Macintosh* volumes I to IV; *Guide to the Macintosh Family Hardware*, second edition.
- MAME (`mac128.cpp`, `macrtc.cpp`, `iwm.cpp`, `floppy.cpp`, `ap_dsk35.cpp`, `as_dsk.cpp`, `ncr5380.cpp`,
  `bus/mackbd`): BSD-3-Clause, ported with their notices (`THIRD-PARTY-NOTICES.md`).
- Zilog: *SCC/ESCC User's Manual*. ANSI X3.131-1986 (SCSI-1).
- Mini vMac is GPL-2.0-only, so it was neither read nor used.
