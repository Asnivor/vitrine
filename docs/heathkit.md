# Heathkit H88 and H89

Core id `heathkit`: Heath's All-in-One Computer of 1979, sold as a kit, and by Zenith Data Systems built up as the Z-89. A Z80
computer in the case of the H19 terminal, which has a Z80 of its own; a serial line joins the two.

## 1. Status

Written 2026-12-24. **Not built or run yet**: everything below is what the code is meant to do.
- **Models.** H88 (cassette interface, MTR-88, 16K) and H89 (H-17 disk controller, MTR-89, 48K); 16K to 64K in either.
- **Terminal.** The H19 with its own program running on its own Z80: 80 x 24 characters and the 25th line, graphics
  characters, reverse video, the beeper, every key.
- **Disks.** Three H-17 drives with hard-sectored disks, read and written, from H8D images.
- **Cassettes.** One recorder to load from and one to save to, at 300 baud, accelerated.
- **Services.** Memory domains (the terminal's RAM too), registers, disassembler, tracer and hooks for the computer's Z80,
  on-screen keyboard, media slots, disk information, drive lights.

Not there: the soft-sectored Z37 controller and the Z-90, the 8" Z47, the three-port serial card, and the H8.

## 2. The hardware as emulated

- **Clocks.** Both boards have a 12.288 MHz crystal and a Z80 at a sixth of it, 2.048 MHz. One clock runs both here.
- **Memory.** The monitor at &0000, 1K of RAM for the disk's ROM at &1400 (written only while the controller lets it), the
  disk's ROM at &1800, RAM from &2000. Bit 5 of port &F2 puts RAM at &0000 as well, for CP/M.
- **Interrupts.** The 2 ms timer is level 1, the single-step logic level 2 and the console's 8250 level 3. Ports &F0, &F1, &FA
  and &FB, the H8's front panel, cause an NMI, which the monitor answers in the panel's place.
- **Console.** An 8250 at &E8 to the terminal's own, at 9600 or 19,200 baud.
- **H-17.** Ports &7C to &7F. A USART writes and reads whole sectors between the holes of a disk with ten sector holes and an
  index hole; the clock is recovered in the drive's electronics. 40 tracks, one side, 100K.
- **Terminal.** A 6845 with 80 x 25 characters of 8 x 10 dots, its keyboard's encoder and two DIP switches, which are
  settings here.

## 3. Firmware

All local only: no permission to redistribute has been found. The ids and SHA-1s are in [firmware.md](firmware.md). The
terminal's three ROMs, MTR-89 and the disk's ROM are required; MTR-88 is for the H88.

## 4. Media

| Slot | Files | |
|---|---|---|
| Disk 1 to 3 | `.h8d` | `B` at the monitor's `H:` starts disk 1. HDOS asks for the date |
| Tape | `.h8t`, `.wav`, `.csw` | H88: `L` loads, `G` starts |
| Tape 2 | records | H88: `D` saves |

An H8D is a disk's sectors alone. HDOS's own disks carry their volume number in the label, which goes into each sector's
header; for any other the number is 0. An H8T is a tape's bytes without its signal.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `h89` | |
| `ram` | sync | as sold | |
| `auto_boot` | sync | off | The H89's switch to start from the disk |
| `memory_test` | sync | off | The monitor's test, which never ends |
| `accelerate` | sync | on | Cassette loading |
| `baud`, `field_rate`, `block_cursor`, `key_click`, `wrap` | sync | 9600, 60 Hz, off, on, off | The terminal's switches |
| `volume`, `tape_volume` | cosmetic | 40, 0 | |
| `phosphor` | cosmetic | white | White, green or amber |

## 6. Checked against

MAME's drivers and the listings of the ROMs. Nothing was compared with a real machine. The rate at which the terminal's keys
repeat is unverified.
