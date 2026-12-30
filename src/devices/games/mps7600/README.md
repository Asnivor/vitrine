<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MPS 7600-001

MOS Technology's Video Game Array with the program "001", in three versions: MPS 7600-001 (60 Hz), MPS 7601-001 and M5601
(50 Hz). The `mps7600` core has the consoles built on it ([docs/mps7600.md](../../../../docs/mps7600.md)).

`Mps7600::run_frame()` plays one frame from the state of the pins. It leaves a picture of elements (field, border, bats, ball,
score), to which the console gives colours, and the sound pin's level on every line.

## Origin

Vitrine's own code. The chip is a small processor with 512 words of ROM, and no reading of that ROM was found. So this
models what the chip does and not how: it can't have the original's faults, if there were any.

| What | From |
|---|---|
| Games, switches, scoring, the three speeds and when they change, five parts of a bat, angles, sounds and their occasions, target's times | MOS's specification of the MPS 7600-001, June 1976 |
| Sizes and places of everything drawn, the digits, what differs in the 7601 and 5601 | captures of four consoles on oldvcr.blogspot.com, measured, and photographs of the Commodores' screens on Wikimedia Commons |
| How far the ball goes in a frame | worked out: steps of whole dots and lines that give the specification's angles |
| Pitch and length of the sounds, the wait before a serve, random numbers, the digit 6 | guessed |

`tests/` is under `[mps7600]`.
