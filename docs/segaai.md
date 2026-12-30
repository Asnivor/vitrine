<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Sega AI Computer (`segaai`)

A computer for small children, sold in Japan in 1986, to schools and through Kumon. The core is in
[`src/cores/segaai`](../src/cores/segaai/README.md).

## Status

Its cards start and play: tried are Okeiko Aiueo, Hanamaru Aiueo, Henshin Kanji, Pinpon Numbers, Eigo no Uta 1, Mozart Academy and AI
Enikki, and Alice World. Kumon's tapes need no card: the machine finds the program on the tape, loads it and starts it, in about
two minutes. Alice World's was played as far as its first scene. The English tapes ("Eigo de") need their own card. The counts of
all sixteen recordings are found.

## The machine

- **Processor**: a V20 at 5 MHz, with 128K of RAM at 00000, the card at A0000 and 256K of ROM at C0000.
- **Picture**: a V9938 with 64K.
- **Sound**: an SN76489A at 3.58 MHz (MAME's guess, by ear), a uPD7759 with 256K of Japanese syllables and words, and the tape's
  left track. Each has its volume.
- **Pad**: the arrow keys and the buttons PL (Z) and PR (X), or a gamepad. **Grey Button** (Space) is the one beside the panel.
- **Touch panel**: the mouse over the picture is the finger on the panel, and its left button presses.
- **Cards**: up to 128K at A0000. A 256K one has its first 16K, two banks of 16K chosen by writes to AFFFE and AFFFF, and all of
  that again at B0000. The two addresses before those are written too, and nobody knows why.

There is no card in the launcher with its picture: no free photograph of the machine was found.

## Ports

| Port | What |
|---|---|
| 00 to 03 | V9938 |
| 04 to 07 | 8255. A: the pad (bits 0 to 5, low when pressed), the speech chip quiet (6), the microphone (7). B: the grey button (0), touched (1), a position to read (2), the keyboard (3), the tape is protected (4), no tape (5), the head is off it (6), the reel (7). C: the motor (0), the solenoids (1, 2), record (3), the keyboard (4 to 7) |
| 08, 09 | 8251: the tape's data |
| 0B | uPD7759: bit 0 for slave mode, and the ROM's upper half by a flip-flop that the writes turn over |
| 0C | SN76489A |
| 0E, 0F | the ROM sets up an 8259 here: see below |
| 14 | uPD7759's data |
| 16, 17 | what is switched on: the interrupts of the V9938 (0), the 8251's transmitter (1) and receiver (2) and the uPD7759 (3), and the tape's narration (4). 17 changes one bit |
| 1C to 1E | the panel's position: Y with bit 0 of 1C, else X. Bit 0 of 1D asks for touches instead |

The interrupts have the vectors F8 to FB. The ROM also writes the words that set up an 8259 to 0E and 0F, with those vectors, and
masks there. But it leaves the speech masked, whose interrupt it needs, and the cards never write those masks: the enable
register does the work, as MAME has it, and 0E and 0F do nothing here.

## The tape

MAME's driver plays no tape title. All of this was worked out here.

- **The transport**, from the ROM's tables at EC1C9: to play, the motor runs and the first solenoid is held for 6 frames; to wind,
  the second follows it for 13; to rewind, the first is held for 13; to stop, the first is held for 6 with the motor off.
- **The reel** changes bit 7 of port B at each count. The ROM counts both edges, forwards or backwards, winds until it is near a
  count and plays from there. After 200 frames without a change it takes the tape to be at its end.
- **The data track** (right): Manchester code, an edge in the middle of each bit whose direction is the bit, and one between two
  that are alike. 7,100 bits a second on Kumon's tapes, 4,800 on the English ones, after a tone. On the recordings a change's first
  edge comes early, by an amount that differs from tape to tape, and a few come much too early or are lost, so the receiver learns
  each tape's and corrects itself (`tape_receiver.*`). All ten Kumon directories then agree with their sums.
- **What is on it**: Kumon's tapes have a directory at count 66 and files, each with a start and an end count, each a record of
  FF, CA, 35, the data and a sum, in characters of 8 bits without parity. The English ones have bursts of eight frames that name the
  tape, a file and the count, in 8 bits with odd parity, which the cards read while they talk.
- **The counts on a recording**: the English tapes give time = 0.9295 n + 0.000465 n^2 seconds for count n, to a second, and
  Kumon's the same times 1.06. Where 0 is, is found when the tape goes in, by the first English frame, the directory or the first
  file (`tape_layout.*`); else it is taken to be at 2 seconds.
- **The wind's speed**, 16 times play, is a guess.

A tape is a FLAC or WAV file of both tracks: speech and music on the left, data on the right.

Not emulated: recording (the tape is always protected), the Japanese keyboard, the Sound Box, the microphone.

## Open items

In the issue tracker, under [`core: segaai`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+segaai%22).
