# Tiki 100

Core id `tiki100`: Norway's school computer of 1984. Kontiki Data sold it as the Kontiki 100 until Thor Heyerdahl
objected to the name; then the firm and the machine became Tiki.

## 1. Status

Runs (2026-12-24): its disks start by themselves, under KP/M and TIKO. What was tried is in section 8; what is missing in section 9.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `kontiki100` | 1984 | Monitor ROM 1.30 |
| `tiki100` | 1984 | Monitor ROM 2.03 W, or 1.35 with the setting `rom` |

Both have 64K of RAM and 32K more for the picture. The later machines with an 8088 card or a hard disk are not here.

## 3. The hardware as emulated

- **Clock.** 4 MHz for the Z80A, 2 MHz for the sound chip and for two of the timer's channels.
- **Memory.** The system register switches the ROM in at &0000 and the picture's memory at &0000 or, with the ROM, at
  &4000.
- **Picture.** 256 lines of 128 bytes: 1024 dots in 2 colours, 512 in 4 or 256 in 16, out of 256. A program changes one
  colour of the palette at a time. The sound chip's port A says which line is at the top.
- **Interrupts.** The Z80's own chips in a chain: CTC, DART, PIO. The CTC's channel 2 counts the output of its channel
  0, and channel 3 that of channel 2. The picture gives no interrupt.
- **Keyboard.** Twelve columns that a counter goes through as the program reads them.
- **Sound.** AY-3-8912, mono.
- **Disks.** FD1797 with two drives. A disk goes into a drive that suits it: 40 tracks or 80, one side or two.
- **Printer.** On the PIO, with its strobe.
- **Serial ports.** What the DART sends, on either port, is printed. A text file in the "serial" slot is sent to channel
  B as another computer on the cable would send it, at the speed that the DART and the CTC are set to. KP/M's program
  TERMINAL shows it.

## 4. Firmware

All local only: no permission to redistribute has been found. See [firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the Norwegian keyboard's legends: `Key Bryt` (break) is Escape, `Key Angre` (undo) Delete, `Key
Slett` (delete) Backspace, `Key Hjelp` (help) right Alt with F7, and `Key F1` to `Key F6` right Alt with F1 to F6. Then
`Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `tiki100` | |
| `rom` | sync | `2.03w` | The Tiki 100's monitor ROM |
| `volume` | cosmetic | 75 | |

## 7. Media

| Slot | Files |
|---|---|
| Drives A and B | `.dsk`, `.img` (the sectors alone: 90K, 200K, 400K or 800K, and the 8088 card's 360K), `.td0`, `.imd`, `.hfe`, `.scp`, and a CP/M program as `.com`, which is put on a disk of its own |
| Serial port | `.txt`, `.asc`, `.bas`, `.hex` |

The machine starts the disk in drive A by itself. A disk without a system needs one that has it in drive A first, and
itself in drive B.

## 8. Checked with

With the machine's own ROMs, by hand and in the tests `[tiki100]`, which are skipped without the local files:

- Disks from TOSEC's set: Tiki-Artist, Tre-Spill II, Farge, Brum-II, Tiki-Invaders, KP/M with Kontiki-BASIC, TIKO with
  Turbo Pascal.
- Each model's start, a typed line, the controls, the refresh rate, a replay and a state halfway.
- KP/M's TERMINAL sends what is typed, and it is printed.

A test ROM of our own (`tests/roms/tiki100`) needs nobody's firmware: it tests the RAM and the
picture's memory, the three modes, the scroll, the sound chip and every key.

## 9. Open items

In the issue tracker, under [`core: tiki100`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+tiki100%22).

## 10. References

- Kontiki Data, *Kontiki 100 technical handbook* (1984).
- MAME `src/mame/tiki/tiki100.cpp` and `src/lib/formats/tiki100_dsk.cpp` (BSD-3-Clause, Curt Coder and Frode van der
  Meeren): the memory's decoding PROM, the keyboard matrix, the disks. No code was taken.
