# Multitech MPF-II and Microdigital TK2000

Core id `mpf2`: Multitech's Micro-Professor MPF-II (Taiwan, 1982), and the TK2000 that Microdigital made of it in Brazil
(1984; the TK 2000 II from 1985). Both have Applesoft BASIC and the Apple II's high-resolution picture, but none of the
Apple's addresses: only software made or changed for them runs.

## 1. Status

Built 2026-12-25. Both models start, calculate, save and load tapes and use disks.
- **Processor.** The shared 6502, at 1.02 MHz as on the Apple II, a cycle at a time.
- **Picture.** 280x192 dots with NTSC's colours, by the Apple II core's video; two pages; the switch that takes the colour
  away. There is no text mode: the ROM draws letters.
- **Sound.** The speaker, turned over by the program.
- **Keyboard and joystick.** The 49 keys of the MPF-II and the TK2000's keys, in their places. The joystick shares the
  arrows' contacts and the full stop's.
- **Cassette.** `.ct2` files as the ROM's own signal, WAV, CSW, and recording.
- **Disk.** The makers' card for a Disk II drive, with two drives.
- **Printer.** The parallel port, with Multitech's own printer of dots (the printout is a picture) or one of characters.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape and disk panels.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `MPF-II` | 1982 | 64K, first 16K |
| `TK2000` | 1984 | 64K; the TK 2000 II with 128K |

Their ROMs differ in few places. The TK2000's BASIC reports errors in Portuguese and has the words `DSK`, `ASS`, `SOUND`, `LM`,
`MOTOR` and `TK2000`; the MPF-II's has `PR#`, `IN#`, `FLASH`, `HCPRT`, `PRTON` and `PRTOFF`. The games tried from Brazilian tapes
(Norad, Papa Tudo, H.E.R.O.) run on both.

## 3. The hardware as emulated

- **Memory.** RAM up to BFFF, the I/O at C000, and from C100 the ROM or, by a switch, the RAM under it. The picture is at 2000 or
  A000. The 16K machine's RAM repeats four times, so both pages are the same.
- **Switches** at C050 to C05F, one address to turn each off and one on: colour, motor A, second page, motor B, the printer's
  strobe, RAM over the ROM, and CONTROL's line. A reset turns them all off.
- **Keyboard.** Eight lines chosen by the bits written to C000; six contacts read at C010, where bit 7 is the tape and bit 6 the
  printer's BUSY. CONTROL is on a line of its own.
- **An address with nothing at it** answers with the byte that the picture is reading, as on the Apple II.
- **128K.** The extra 64K appears at D000 to FFFF in blocks of 16K, whose first 4K has two halves. The switches at C080 to C08B
  follow the table of Microdigital's manual, which isn't the Apple's language card: there it is the odd address C081 that both reads
  and writes the RAM.
- **Disk card.** Its registers are at C090 and its ROM at C100, the only place where the ROM looks for one. The ROM is Apple's own
  341-0027. It finds its slot by calling FF58, where these machines have `07 D8 60`: an undocumented instruction and the RTS that it
  is called for.
- **Frame.** 262 lines of 65 cycles, 59.9 Hz. The TK2000 makes PAL-M: the same lines, from a crystal 0.1 % slower.

## 4. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md). The disk card's two ROMs are the Apple II's.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `MPF-II` | |
| `ram` | sync | `64` | `16` on the MPF-II, `128` on the TK2000 |
| `disk_card` | sync | `auto` | fitted when a disk is in drive 1 as the power comes on |
| `printer` | sync | `mpf2` | MPF-II: Multitech's dot printer; `parallel` for one of characters. The TK2000 always has the second |
| `remote` | sync | off | TK2000: the recorder's motor lead is in MOTOR A |
| `accelerate` | sync | on | the ROM's waits are cut short while a tape plays |
| `colour` | cosmetic | `NTSC` | or a monochrome monitor |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.ct2`, `.wav`, `.csw` |
| Disk drive 1, 2 | as the Apple II's: `.dsk`, `.do`, `.po`, `.nib`, `.woz` and flux |

- **Tapes.** `LOADT`, Enter and Play. Most games start by themselves. A BASIC program wants `RUN`, and a single piece of machine
  code `CALL` and its address. `SAVET "NAME"` writes one.
- **Disks** start at power-on. TKDOS 3.3 is Apple's DOS 3.3 changed for the machine; its disks can't be told from the Apple II's by
  their contents, so the game shelf goes by names (`TK2000`, `TKDOS`, `MPF-II`).
- **From the shelf** a `.ct2` file is loaded and started. Two games start elsewhere than at their beginning, and
  `loading.cpp` knows their addresses. A recording is loaded; where it starts can't be known.

- **Printing on the MPF-II**: `PRTON` and `PRTOFF` around what is to be printed; `HC`, or CONTROL and P, prints the screen. The ROM
  draws the letters itself, forty bytes of dots a row.

## 7. Checked with

- 31 TK2000 tapes, of which all load and start (Karateka's second part and Minotauro's belong to the first).
- TKDOS 3.3: it starts on both models; CATALOG, SAVE and RUN on the TK2000. A disk with vi65.
- Two tapes of real MPF-II sound, by the project linked below: its keyboard test, which shows every contact, and Paintball.
- A test ROM of our own (`tests/roms/mpf2`), with the 128K's banks.

A tape's leader ends with a half wave of 456 µs, close to the limit by which the same ROM tells long from short. The accelerated
loader therefore has to count the ROM's loop to the cycle: 13, as its branch crosses a page.

## 8. Not done

- The TK2000's REPEAT key does nothing: neither the manual nor the ROM says what it is wired to. On the real machine both RESET keys
  must be pressed together; here one is enough.
- PAL-M's slightly different hues.
- Motor B, which would run a second recorder.
- The MPF-II's Chinese character card, which the ROM looks for, and other cartridges.
- A disk image `TK2048_AUTO_BRUN.dsk` says NAO HA ARQUIVO: its catalogue is empty.

## 9. References

- *TK2000 II, Manual Técnico*, Microdigital: <https://archive.org/details/TK2000_II-Manual_teecnico>.
- *MPF-II User's Manual*, Multitech: <https://archive.org/details/multitech-mpf-ll-users-manual>.
- MAME `src/mame/apple/tk2000.cpp` (BSD-3-Clause, R. Belmont, M. Capdeville): facts.
- vitasam's MPF-II project, for its tapes: <https://github.com/vitasam/mpf-ii_retro_6502>.
