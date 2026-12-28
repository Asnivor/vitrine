<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 2600 (`atari2600`)

Atari's Video Computer System of September 1977: a 6507, a TIA, a 6532 with 128 bytes of RAM, and a cartridge. There is no other
memory and no program in the console. The TIA makes one line of picture from its registers, and the game changes them while the line
is drawn, so everything hangs on the clock in which a write arrives.

| Model | What |
|---|---|
| `vcs` | the console of 1977, NTSC |
| `jr` | the 2600 Jr. of 1986, NTSC. The same machine in a small case |
| `vcspal` | PAL: 50 Hz games, 104 colours |
| `vcssecam` | SECAM: eight colours, one for each brightness, and always "black and white" to the game |

## Clocks and frames

The colour clock (3.579545 MHz; 3.546894 on PAL and SECAM) is a dot; 228 make a line, of which 160 are picture. The CPU has a third
of it. In each cycle the core looks at RDY, gives the TIA three clocks and the 6532 one, and then makes the CPU's access. After WSYNC
the CPU's next read therefore ends three clocks into the line, as on the console.

The game makes the vertical sync itself, so the frame ends where it does. The set shows 240 lines from the 17th after the sync on
NTSC, and 288 from the 21st on PAL. A picture without a sync is cut after 320 or 370 lines. Movies hold frames of whatever length
the game made.

## Address map (13 lines)

| Lines | What |
|---|---|
| A12 | the cartridge |
| A7 low | the TIA. It drives two bits of a read at most; the others keep what was on the bus |
| A7 high, A9 low | RAM |
| A7 and A9 high | the 6532's ports and timer |

## Cartridges

An image is a bare dump, so its kind has to be found out: by size, by the code that such games switch banks with, and for some by
the image's MD5. This is Stella's method, with its table. The setting "Cartridge type" overrules it. The kinds are listed in
`cartridge.h`: Atari's own with and without the Superchip, Parker Brothers, M Network, Activision, Tigervision, CBS, UA, CommaVid,
Coleco, Wickstead, Amiga, several homebrew ones, Activision's DPC of Pitfall II and the Starpath Supercharger.

A cartridge with several games shows the next one each time the console is turned off and on.

**Supercharger.** 6K of RAM that a program of 2K in the cartridge fills from tape. That program isn't free, so ours stands in for
it: it asks for the load that the game wants and starts it. Files of 6K and of 8448 bytes for each load are taken.

A recording of the tape (WAV or FLAC) goes into the same slot. The program is read out of the sound when it is put in, so there is
no waiting for the tape. Its loads have checksums: those that don't agree are left out, and a recording without a whole load is
turned away. The tapes go on with other games or tastes of them after their own; turning the console off and on shows the next.

**Not there:** cartridges with an ARM processor (DPC+, CDF, BUS, ELF), and those of 1K banks named 3EX with more than 32K of RAM.
They are turned away with a message.

## Controllers

What a game wants is told from its code or the table; "Left controller" and "Right controller" overrule it. Players are given to
what is plugged in by turns: a joystick has one, a pair of paddles two.

| Controller | Player's controls |
|---|---|
| Joystick | stick and Button |
| Paddles | Left and Right turn it, or the axis (player 1's follows the mouse), and Button |
| Keypad | keys of their own: 1 2 3, Q W E, A S D, Z X C on the left, the numeric keypad on the right |
| Driving controller | Left and Right turn it, or the axis |
| Genesis pad | Button 2 is C |
| Booster grip | Button 2 is the booster, Button 3 the trigger |

The console's switches: Reset (Return, Start), Select (Tab, Back), the difficulties (F and V, LB and RB; B at the start) and
Colour (B, LT).

## Open

- CompuMate, MindLink, Kid Vid, trak-balls, the light gun, QuadTari and AtariVox.
- RAM is cleared at power on. On the console it is anything, and some games take their chance from it.
- The colours are Stella's standard ones. An NTSC console's hues also depend on a trimmer in it.
- The makes of TIA differ in rare cases; the setting "TIA" has those that Stella describes.

## Checked

- `[tia]`: the line, the objects' places, HMOVE, collisions, paddles, triggers, tones.
- `[atari2600]`: the bank switching of each family; real cartridges (local).
- `tests/roms/atari2600`: our own cartridges.
