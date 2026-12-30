# Altair 8800 and IMSAI 8080

Core id `altair`: MITS' Altair 8800 of 1975, the first computer sold in numbers as a kit, and IMSAI's 8080 of 1976, which
took over its bus. Both are an 8080, a front panel, and a bus with whatever boards their owner bought. Here those are
memory, a serial board with a terminal, and a disk controller.

## 1. Status

Monitors, CP/M and BASIC from disk, programs in HEX files and the front panel were tried with real software (tests `[altair]`).

- **Models.** Altair 8800 (88-2SIO, 88-DCDD, the turnkey board's monitor and boot loader ROMs) and IMSAI 8080 (SIO-2, FIF,
  the monitor ROM); 4K to 64K in either.
- **Terminal.** A Heath H19, the one the Heathkit core has: neither maker's own terminal has a ROM dump.
- **Front panel.** Every lamp of the bus, glowing as long as its line was on in the frame, below the terminal's picture;
  the switches on the on-screen keyboard. Programs can be entered, stepped and stopped, and Kill the Bit can be played.
- **Disks.** Four drives, read and written, from `.dsk` images.
- **Programs.** Intel HEX files go straight into memory and start: MITS' BASICs, games, monitors.
- **Services.** Memory domains (the terminal's RAM too), registers, disassembler, tracer and hooks for the 8080, on-screen
  keyboard, media slots, disk information, drive lights.

Not there: the 88-ACR and MIO cassette boards, the Dazzler and VDM-1 pictures, IMSAI's VIO, the Tarbell disk controller
(so CP/M disks made for it don't start), vectored interrupts, memory protection, a printer.

## 2. The hardware as emulated

- **Clocks.** The 8080 runs at 2 MHz without wait states. The machine's own clock is the terminal's 12.288 MHz crystal, of
  which a state is 768/125 ticks; the disks count the 8080's states.
- **Altair 8800.** Turnmon at &FD00 and the disk boot loader at &FF00, RAM below them. Ports: 88-DCDD at &08 to &0A,
  88-2SIO at &10 to &13 (the second line has nothing on it), the first serial board, the 88-SIO, at &00 and &01 for
  programs that know only that one (4K BASIC 3.2; the terminal is on the board last sent to), the switches A8 to A15 at &FF.
- **IMSAI 8080.** The monitor's 1920 bytes at &D800, and at &0000 too after a reset, until port &F3 says otherwise (bit 6:
  not at &0000; bits 6 and 7: nowhere). Ports: SIO-2 at &02 to &05, the FIF at &FD, the switches at &FF, where a write
  lights the panel's eight lamps for the bits that are 0.
- **88-DCDD.** 77 tracks of 32 hard sectors of 137 bytes, one byte every 32 microseconds, all by the program.
- **FIF.** The board's own 8080 isn't run, as no dump of its program is known: what it does is done directly.
- **Front panel.** Single Step does a whole instruction; the real ones step a machine cycle. Examine, Deposit and Step work
  while the processor is stopped, Reset at any time.

## 3. Firmware

All local only: no permission to redistribute has been found. The ids and SHA-1s are in [firmware.md](firmware.md). The
terminal's three ROMs, Turnmon and the boot loader are required; the IMSAI's monitor is for that model. The boot loader 4.1
is the better one: it sets the serial board up, the earlier one leaves that to the disk.

## 4. Media

| Slot | Files | |
|---|---|---|
| Disk 1 to 4 | `.dsk` | Altair: 337,568 or 337,664 bytes. IMSAI: 256,256. A disk in the first drive starts at power-on |
| Program | `.hex` | Intel HEX, into RAM; it starts at the address in its last line, or its lowest if that is 0 |

Without a disk the Altair starts Turnmon, whose prompt is a dot (`M` shows memory, `D` changes it, `J` jumps, each with six
octal digits), and the IMSAI its monitor, which waits for the space bar.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `altair8800` | |
| `ram` | sync | 64K | |
| `start` | sync | by itself | Or stopped, for the front panel's switches |
| `sense` | sync | 0 | Switches A8 to A15 at power-on; BASIC chooses its terminal by them |
| `baud`, `field_rate`, `block_cursor`, `key_click`, `wrap` | sync | 9600, 60 Hz, off, on, off | The terminal's switches |
| `panel` | cosmetic | on | Shows the front panel |
| `volume`, `phosphor` | cosmetic | 40, white | The terminal's |

## 6. Checked against

MITS' manuals, the ROMs and boot sectors, disassembled, and MAME's drivers. Nothing was compared with a real machine. The
FIF's timing and its error codes are guesses.

## Open items

In the issue tracker, under [`core: altair`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+altair%22).
