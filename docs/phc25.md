# Sanyo PHC-25

Core id `phc25`: Sanyo's home computer of 1982, sold in Japan and, with other ROMs, in France.

## 1. Status

Built (2026-12-23):
- **Models.** The European machine, and the Japanese one, whose software hasn't been tried.
- **Picture.** An MC6847 with 6K of memory: text and its semigraphics, four colours at 128 x 192 and two at 256 x 192.
- **Sound.** The PSG-01 add-on: an AY-3-8910 with two joystick sockets.
- **Tape.** `.phc` files as BASIC's own signal, WAV and CSW; recording. Loads are accelerated by default.
- **Printer.** What it prints goes to Vitrine's printer output.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The machines

| `model` | Sold in | Field | |
|---|---|---|---|
| `phc25` | France | 50 Hz | Picture through its RGB lead |
| `phc25j` | Japan | 60 Hz | Kana in the character ROM |

Both have 16K of RAM, 6K for the picture and 24K of ROM.

## 3. The hardware as emulated

- **Memory.** ROM to &5FFF, the picture at &6000 to &77FF, RAM from &C000.
- **Ports.** &00 the printer's data; &40 the tape, the sync, the printer's strobe and the picture's mode; &80 to &88 the
  keyboard's lines; &C0 and &C1 the PSG.
- **Clock.** The Z80A at 4 MHz. The PSG at 2 MHz: `PLAY "O4A"` sets a period of 284, which is 440 Hz.
- **Interrupt.** The picture's field sync asks for it, until it is taken.
- **Field rate.** No schematic was found, so 50 and 60 Hz are a conclusion. Both ROMs add 6 to `TIME` at each interrupt,
  which counts 1/300 s only at 50 Hz; the Japanese machine's `TIME` then runs fast. The European one is taken as 50 Hz
  because it was sold for French televisions. MAME has 62.3 Hz with a note that it is unsure.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md). Each machine has a character ROM of its own; the Japanese one's (`022_04a.ic6`) has kana.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. `P1` and `P2` with `Up`, `Down`, `Left`, `Right` and the fire buttons
are the PSG-01's joysticks: the first is on the numeric keypad and pad 1, the second on pad 2. Then the tape's six
buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `phc25` | |
| `psg` | sync | on | The PSG-01 add-on |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 75, 0 | |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.phc`, `.wav`, `.csw` |

The machine first asks `Screen ?`, how many pages of screen memory to keep: type 1 for most programs, 2 for those that
draw on a second page (*Blackjack* stops with an error otherwise), and Return. Then `CLOAD`, Return, Play, and `RUN` when
it is in. Vitrine types this itself for a `.phc` file, and sees in the program how many pages it needs.

A `.phc` that starts with `EA` is a picture, which a program loads with `SLOAD`: Vitrine types nothing for it.

The European model's keys type small letters, and capitals with Shift or after Key Lock; the Japanese one's are the other
way round. BASIC takes its words in either, but `PLAY`'s notes have to be capitals.

## 8. Checked with

By hand, all 30 `.phc` files here: 29 programs load by what Vitrine types and reach their title, menu or question, and
the last, *INTRO*, is the picture that *ORAN* (Citadelle 1) loads: put it in the drive while ORAN waits, and press Play.
The tests load and start *Packman*, *Crash* and *Laser*. *Othello* and *Casse-Briques* load from recordings of
the maker's own cassettes (side A).

Tests: `[phc25]` (`src/cores/phc25/tests/` and the tape format's own), those marked "(local)" with the firmware: BASIC,
the field's timing, text and graphics, `PLAY`, the joysticks, the tape at both speeds, the programs, saving, the printer
and states.

## 9. Not done

- **No tape of the Japanese model's own** has been found. Its BASIC starts, calculates and shows its kana.
- **MAP-1010**, a program in the software list, is not among the files.
- **The loop that polls ESC** while the tape is searched is not accelerated.
- **A model card.** Commons has no photograph of the machine.

## 10. References

- MAME `src/mame/sanyo/phc25.cpp` and `src/lib/formats/phc25_cas.cpp` (BSD-3-Clause, Curt Coder and Robbbert): the maps,
  the ports and the files' layout. No code was taken.
- The machine's own ROMs, for the tape's times and what each port bit does.
