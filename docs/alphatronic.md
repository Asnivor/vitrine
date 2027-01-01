# Triumph-Adler alphaTronic PC

Core id `alphatronic`: the home and office computer that the typewriter maker Triumph-Adler sold from 1983, in America
as the Royal alphaTronic PC. It shares its name, and nothing else, with the firm's earlier alphaTronic P1 to P4.

## 1. Status

Runs (2026-12-24): BASIC, cartridges, tapes, Disk BASIC and CP/M. What was tried is in section 8; what is missing in
section 9.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `pal` | 1983 | 50 Hz |
| `ntsc` | 1983 | 60 Hz, American keyboard |
| `bicom` | 1985 | BiCom's graphics board, with a BASIC, monitor and characters of its own |

All have 64K of RAM, 4K for the picture and 32K of ROM.

## 3. The hardware as emulated

- **Memory.** BASIC at &0000 to &5FFF, or RAM; the cartridge at &A000 to &DFFF, or RAM; one half of the monitor or the
  other at &F000, or the picture.
- **Picture.** An HD46505 with 40 or 80 characters a row, each with one of eight colours for itself and one for its
  ground. BiCom's board adds dots in one colour.
- **Interrupts.** An 8259: the recorder's characters, and the frame. The BASIC reads the keyboard at the frame's.
- **Cassette.** An 8251 behind logic that makes and tells two waves of 2400 Hz from one of 1200, at 1200 bits a second.
- **Floppy unit.** A uPD765 and an 8257, two drives of 40 tracks, two sides, 16 sectors of 256 bytes. The monitor looks
  for the unit after a reset, and with one it starts from a disk or not at all. The setting `disks` therefore switches
  it on only if drive A has a disk then. Port &F0 starts the motors with bit 0 and holds the uPD765 in reset while bit
  7 is 0; read, bit 7 says that the motors stand still. They run on for two seconds after the program lets them go. All of this
  is from what CP/M does with the port, and the two seconds are a guess: no circuit diagram was found.
- **Beeper.** 2.4 kHz, on or off.
- **Printers.** One on port &30 with its strobe, and one on the 8251's serial line.

## 4. Firmware

All local only: no permission to redistribute has been found. See [firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the legends of the keyboard that the setting `keyboard` names. `Key Graph` is Page Up, `Key
Break` End, `Key Clear Home` Home and `Key F1` to `Key F6` right Alt with F1 to F6. Then the recorder's buttons, `Reset`
and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pal` | |
| `keyboard` | sync | the model's | `german`, `american` or `international`: the legends, and what the machine's switches say |
| `disks` | sync | `auto` | The floppy unit |
| `accelerate` | sync | on | Eight frames for one while a tape plays |
| `printer` | sync | on | A printer on the parallel port and the serial line |
| `volume` | cosmetic | 50 | |
| `monitor` | cosmetic | `colour` | or `amber` |

## 7. Media

| Slot | Files |
|---|---|
| Cartridge | `.bin`, `.rom` of 8K or 16K |
| Tape | `.wav`, `.csw` |
| Drives A and B | `.td0`, `.dsk`, `.img`, `.imd`, `.hfe`, `.com` |
| Serial port | `.txt`, `.asc`, `.bas`, `.hex` |

- **Disk**: put it in drive A before the machine is on, or press `Reset` after.
- **A lone `.com`** is put on a disk in the alphaTronic PC's CP/M format. Start it under CP/M from another drive,
  with a system disk in drive A.
- **Cartridge**: put it in and press `Reset`.
- **Tape**: `CLOAD`, Return, Play; then `RUN`, Return.
- **Serial port**: put a text file in the `serial` slot. Under CP/M, `PIP CON:=TTY:` shows it on the
  screen and `PIP NEW.TXT=TTY:` keeps it.

## 8. Checked with

With the machine's own ROMs, by hand and in the tests `[alphatronic]`, which are skipped without the local files:

- The cartridge Cross Chase; the CP/M 2.2 system disk, with `DIR`; Disk BASIC 5.26B; BiCom's disk of examples, to BASIC's
  `Ok`. A BASIC program saved to tape, loaded again and run. No tape made at the time was found.
- Each model's start, a typed line on each keyboard, the controls, the refresh rate, a replay and a state halfway.

A test ROM of our own (`tests/roms/alphatronic`) needs nobody's firmware: it tests the RAM, both halves
of the monitor's place, BiCom's 64K, the colours, the beep, the frame's interrupt and every key.

## 9. Notes

- **Copy-protected disks**: a disk is kept as the sectors of the machine's own format.

## Open items

In the issue tracker, under [`core: alphatronic`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+alphatronic%22).

## 10. References

- The machine's own ROMs, disassembled: the keyboard's tables, the start, the recorder, the disks.
- MAME `src/mame/triumph/alphatro.cpp` (BSD-3-Clause, Robbbert and Dirk Best): the memory, the ports, the colours and
  BiCom's graphics. No code was taken.
