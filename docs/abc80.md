# Luxor ABC 80

Core id `abc80`: the ABC 80, the Swedish home, school and office computer that Dataindustrier AB designed and Luxor made
in Motala from 1978.

## 1. Status

Working (2026-12-24): tapes in real time and accelerated, the games as `.bac` files, saving on a disk and loading it
again. To BASIC the ABC 830's drives are `MO0:` and `MO1:`; another name gives `ERR 42`.

- **Machine.** Z80 at 3 MHz, 16K of memory with 16K more on a card, three versions of the BASIC.
- **Picture.** 40 by 24 characters and blocks, from the machine's own counters' PROMs and character generator.
- **Sound.** The SN76477 with the machine's parts round it.
- **Keyboard.** The real rows, with the Swedish letters.
- **Tape.** WAV and CSW, loading and saving, with the motor under the machine's control. Loads are accelerated by default.
- **Disk.** Luxor's ABC 830, 832 and 838 units, run by their controller's own processor and ROM; three DOS ROMs.
- **Options.** The TKN80 card's 80 columns, and the ABC 80 L's extended BASIC.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keyboard, tape and disk panels.

## 2. The machine and its options

| Setting | What it adds |
|---|---|
| `ram` 32 | 16K at &8000, as most machines came to have |
| `rom` | The BASIC, by the number its checksum program prints. 10042 changed one ROM; 11273 is the last and goes with the TKN80 |
| `disk` | A unit of two drives on the ABC bus, with the ROM in `dos` at &6000 |
| `tkn80` | A card with 2K of picture memory at &5800 that switches between 40 and 80 columns, and changed parts of two ROMs |
| `extended_basic` | The ABC 80 L's 2K ROM at &5000 |

There is one model, and so one card on the start screen. MAME's list has further ROM sets (the ABC 80 L among them);
what differs in them is in the settings above.

## 3. The hardware as emulated

- **Clock.** 11.9808 MHz, of which the Z80 takes a quarter. 192 cycles a line, 313 lines, 50 Hz.
- **Memory.** BASIC to &3FFF, picture at &7C00, memory card at &8000, the machine's own RAM at &C000. The picture and the
  Z80 don't get in each other's way: no waits.
- **Picture.** The horizontal, vertical, line and attribute PROMs say where each cell's character is and what its first
  column's codes change. A character's rows come from the SN74S263, whose blocks are 2 by 3 to a cell.
- **Interrupts.** The vertical blanking is the NMI, which keeps BASIC's clock. The PIO interrupts for a key and for the
  tape, by its vector.
- **Ports.** Bits 0, 1, 2 and 4 are decoded: &00 to &07 the ABC bus and the sound latch (&06), &10 to &13 the PIO.
- **Keyboard.** It gives a code in Sweden's ASCII on the PIO's port A, with a strobe in bit 7 for as long as the key is
  down. BASIC repeats a held key. The keyboard's own processor has not been dumped, so the codes are the legends'.
- **Tape.** Either edge of the signal clears a latch, whose bit in port B interrupts. BASIC sets it again and times the
  next. A change on the way out is written by the same port, and another bit of it is the motor's relay.
- **Disk.** Commands and data go over the bus to the 55 21046 card, a Z80 with a DMA chip and an FD1793 of its own
  (`devices/storage/drives/luxor_55_21046`), which runs its real ROM.
- **TKN80.** Reading port &03 gives 40 columns and &04 gives 80, as the card's ROM does.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).
BASIC 9913, the four picture PROMs and the character generator are needed; the rest go with their settings.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: Å is `[`, Ü `]`, Ö `;`, Ä `'`, É the key left of 1, `<` `\`,
`+` `=` and the machine's `'` Delete. CapsLock is UPPER CASE, which is on at the start. The arrows are the machine's own two
(Left and Backspace, Right and Tab). Then the tape's buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `abc80` | |
| `ram` | sync | 32 | 16 or 32 |
| `rom` | sync | 9913 | 9913, 10042, 11273 |
| `disk` | sync | `none` | `abc830`, `abc832`, `abc838` |
| `dos` | sync | `ufd20` | `ufd20`, `dosdd80`, `abcdos` |
| `extended_basic`, `tkn80` | sync | off | |
| `accelerate_loaders` | sync | on | Cuts short the waits between the tape's edges |
| `volume`, `tape_volume` | cosmetic | 50, 10 | |
| `colour` | cosmetic | White | White, Green, Amber |

Presets: the machine, the machine with each disk unit, and with the TKN80 card.

## 7. Media

| Slot | Files | What to type |
|---|---|---|
| Tape | `.wav`, `.csw` | `RUN CAS:` and Enter, then Play |
| Disk drive 0 and 1 | `.dsk`, `.img`, `.td0`, `.imd`; written back in the order they came in | `RUN "NAME"` |
| Program | `.bac`, put into memory once BASIC is up | `RUN` |

A disk for a unit that isn't there offers the preset that has it. Sector images don't say in which order their sectors are:
the files on the disk do (`devices/storage/floppy/formats/luxor/README.md`). The media tool lists and extracts the files.

## 8. Checked with

Nothing has been run yet. Checked by reading, against the files in `tests/data/local/abc`: the ROMs' SHA-1s, and the disks'
directories (every file on the ABC 80's own disk images is found whole).

Tests: `[abc80]` (`src/cores/abc80/tests/`), most of them with the firmware and media.

## 9. Not done

- **Codes of the keys with Ctrl and of É**: taken from the legends, for want of the keyboard's ROM.
- **Single-density disks** of ABC-DOS: read as disks; the media tool doesn't list their files.
- **Other cards** on the ABC bus: printers, networks, the 64K memory cards.
- **The start screen's picture** is of a machine with Metric's name on it, the same but for the badge.

## 10. References

- MAME `src/mame/luxor/abc80.cpp`, `abc80.h`, `abc80_v.cpp` (BSD-3-Clause, Curt Coder): the maps, the PROMs' use, the
  sound chip's parts, the program file's layout.
- The ROMs' own code.
- Photographs of the machine (Wikimedia Commons): the keys and their colours.
