<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Emerson Arcadia 2001 and its relatives (`arcadia`)

A console of 1982 that Universal Appliances in Hong Kong made for many sellers, and that others built from the same chips: some thirty
names from Canada to New Zealand. It is a Signetics 2650A with a 2637 UVI, the younger sister of the VC 4000's 2636, and 512 bytes of
memory. There is no firmware.

| Model | Television | FLAG turns the colours over | The 2637 | Keys on a pad |
|---|---|---|---|---|
| `arcadia` Emerson Arcadia 2001; Leisure Vision in Canada | NTSC | no | in the upper half of each 8K | 12 |
| `bandai` Bandai Arcadia | NTSC | yes | the same | 12 |
| `hmg2650` Hanimex HMG 2650; Tele-Fever, Leonardo, Schmid TVG 2000, Ormatu, Tunix and others | PAL | yes | the same | 12 |
| `mpt03` Soundic MPT-03; Intelligent Game, Tempest, Prestige, Poppy, Rowtron 2000, ITMC and others | PAL | yes | at 1800 only | 12 |
| `palladium` Palladium Video-Computer-Game; Mr. Altus, Polybrain, Trakton | PAL | yes | at 1800 only | 16 |

The families' cartridges have four shapes and the same contents, so every game goes into every model here.

## Map

| Address | What |
|---|---|
| 0000-0FFF, 2000-2FFF, 4000-4FFF, 6000-6FFF | cartridge, 4K at a time; what it hasn't got repeats the last |
| 1800-18FF, 1A00-1AFF | memory: rows of characters, the objects' places, pitch and volume, and 84 bytes for the program |
| 1900-1907 | the keypads, a column each; 1903 and 1907 are the Palladium's four more |
| 1908 | Start, Select, Option |
| 1980-19FF | the 2637's own: the program's characters, colours, collisions, sticks |

Golf's 6K have their last 2K at 4000, Space Vultures' at 2000. The core has them at both.

A key pulls one of the lower four bits high. The upper four aren't connected and read as ones. SENSE is the vertical reset.

## Time

The dot clock is 3.58 MHz (NTSC) or 3.55 MHz (PAL), and the CPU has a quarter of it. A frame is 227 dots by 262 or 312 lines. The 2637
stops the CPU while it fetches: a line for the objects' places, and one before each row of characters, which is a tenth of the CPU's time
with 26 rows. More on the chip is in [`src/devices/video/s2637/README.md`](../src/devices/video/s2637/README.md).

## Playing

The stick is the arrow keys or a gamepad's; the second player has I, J, K and L. The buttons on the pad's side are its key 2, which is A on
a gamepad. X is 1, B is 3, Y is 5, LB Clear, RB Enter. Start starts, Back is Select, and LT is Option. Emerson's sticks are switches, the MPT-03's
and the Palladium's turn potentiometers: a gamepad's stick gives all values in between on every model.

## Open

- That a fetch takes the bus for exactly one line is worked out from the wait in *3D Bowling*. No measurement was found.
- Where a line's first dot stands on the television isn't known. The characters are put in the middle.
- Whether Bandai's console has the gates behind FLAG: assumed, as *Dr. Slump*, sold in Japan alone, uses it.
- The sticks can be read more than once in a vertical reset here. The chip's manual says once.
- The Tele-Fever is said to have memory at 1000 and 1200 of its own. No game is known to use it.
- Two more controllers can be plugged into Emerson's console. Nothing used them.

## Checked

- `[s2637]`, `[arcadia]`; `tests/roms/arcadia`, our own cartridge, in all five models.
- Real cartridges (local).
