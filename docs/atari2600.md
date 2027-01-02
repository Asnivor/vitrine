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

The colours are Stella's. An NTSC console makes each hue by one more step of a delay, and a trimmer inside sets how long a step is:
the setting "Colour trimmer" turns hue *n* by *n* - 1 times as many tenths of a degree from them. It is for the NTSC consoles only.

The memory is cleared at power-on, or filled by chance from the number in "Memory at power-on", which a movie keeps. Turning the
console off and on goes on with the same row of numbers.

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
| Trak-ball (CX22, CX80), ST mouse, Amiga mouse | the host's mouse where it is chosen by hand, or the stick; Button |
| MindLink | Left and Right, or the axis, for the brows' place; Button raises them |
| QuadTari | two joysticks. The first ones of both ports are given out before the second |
| SaveKey, AtariVox | none: 32K of memory (a 24LC256) in the right port |

**Balls and mice** turn evenly through a frame, and their pins are worked out anew for each read, as the programs count every step.
A definition has the host's mouse only where the setting names a ball or a mouse: with it there, a click on the picture takes the
pointer, which would be wrong for every other game.

**The MindLink** was never sold; *Telepathy* and *Bionic Breakthrough* are prototypes for it. Pin 3 is low when it has a message, and
pin 4 gives the sixteen bits of it, lowest first, one for each time that the program lets pin 1 go high. Places run from 0C00h to
6000h here; *Telepathy* takes 6500h and more for raised brows. The first pulse on pin 2 after a message asks for the next, which
comes here with each frame.

**The QuadTari** shows its second joysticks while VBLANK holds the paddle inputs low. A program knows it by the port's two paddle
inputs, of which one is low and one high. The switch is taken as instant; on the real one it takes up to a line.

**The SaveKey** keeps one memory for each game here, as battery memory is kept everywhere in Vitrine. The AtariVox's voice isn't
there, and neither are the CompuMate's keyboard and the Kid Vid's tapes.

The console's switches: Reset (Return, Start), Select (Tab, Back), the difficulties (F and V, LB and RB; B at the start) and
Colour (B, LT).

## Open items

In the issue tracker, under [`core: atari2600`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+atari2600%22).

## Checked

- `[tia]`: the line, the objects' places, HMOVE, collisions, paddles, triggers, tones.
- `[atari2600]`: the bank switching of each family; the pins of the balls, mice, MindLink, QuadTari and SaveKey; real cartridges
  (local). *Telepathy* follows the MindLink. No program for a trak-ball, a mouse or the QuadTari has been tried.
- `tests/roms/atari2600`: our own cartridges.
