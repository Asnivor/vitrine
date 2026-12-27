<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# RCA Studio II and its relations (`studio2`)

RCA's console of January 1977: a CDP1802, a CDP1861 that shows memory by DMA, two keypads in the case, no colour, and a
loudspeaker of its own. Five games are in ROM. Toshiba made the Visicom COM-100 from it for Japan in 1978, with colour, and
Soundic of Hong Kong a PAL one with RCA's CDP1864, which many sold under their own names.

| Model | Console | Differences |
|---|---|---|
| `studio2` | RCA Studio II | |
| `visicom` | Toshiba Visicom COM-100 | two bits a dot, 2K of ROM, cartridges of its own beside the console's games |
| `mpt02` | Soundic Victory MPT-02; Hanimex MPT-02 (without games of its own), Mustang 9016 Telespiel Computer, Sheen M1200, Conic M-1200, Academy Apollo 80 | PAL, a colour for every eight dots, the CDP1864's tone |

The MPT-02 runs the Studio II's cartridges, and the Studio II those made for it later.

## How it works

- **Memory** is in the table at the head of `studio2.cpp`. The Studio II's 512 bytes answer wherever address line 9 is low and
  no ROM is; a cartridge replaces the ROMs of the five games at 0400, and may have more at 0C00.
- **Picture.** The CDP1861 asks for 128 lines of eight bytes. The program's interrupt points it at the same eight bytes for
  four lines, which gives 64 by 32 dots. On the Visicom the byte's place in its page picks one from each of two pages, 1100 and
  1300, for four colours. On the MPT-02 there are 64 cells of colour at 0B00.
- **Keypads.** OUT 2 chooses a digit; EF3 says whether it is down on the left keypad, EF4 on the right.
- **Clear** is the console's button. It resets the processor; memory stays. A game is then chosen on the left keypad.
- **Sound.** The Studio II's Q lets a 555 timer run at about 600 Hz. `buzzer.h` works out the circuit's five capacitor
  voltages, so a note starts 2 ms late, sags in pitch, and lasts some 20 ms longer than Q; and because the loudspeaker is
  behind 4.7 uF only the wave's edges are heard. The MPT-02's Q lets the CDP1864's tone out: 506 Hz unless the program
  sets another, and it goes back to that each time Q falls.

## Speeds

- Studio II: an oscillator of gates, about 1.76 MHz, which gives 60 pictures a second.
- Visicom: 3.579545 MHz by two. MAME's notes have a measured console at 15.8387 kHz a line and 60.4533 Hz a picture. That is
  113 clocks a line where the CDP1861 has 112, so the processor loses one a line; the core runs it at 1.773934 MHz, which gives
  the measured picture.
- MPT-02: a crystal of 1.75 MHz, 312 lines, 50.08 Hz.

## Media

`.bin` and `.rom` hold the ROMs one after the other: up to 1K for 0400, and what is beyond that for 0C00; on the Visicom up to
2K for 0800. `.st2` says for each 256 bytes where they go. A cartridge starts by itself, and most then wait for a digit on the
left keypad.

## Open

- What the Visicom's Q sounds: 300 Hz is MAME's guess. Its colours are MAME's.
- Whether the Visicom's and the MPT-02's memory answers at more addresses than those the programs use.
- The Studio II's oscillator varies from one to the next.
- The MPT-02 without games of its own isn't a model: it does nothing without a cartridge, and is the same with one.

## Checked

- `tests/roms/studio2`: our own ROMs for the three, and cartridges (`[testrom]`).
- `[studio2]`: the cartridge files, the buzzer's pitch and its tail, the memory's repeats, and with the real ROMs (local) the
  games and the cartridges.
