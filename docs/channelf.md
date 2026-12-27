<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fairchild Channel F (`channelf`)

The first console with a processor and games on cartridges, sold from November 1976.

## 1. Status

| Model | Console | Processor | Lines, fields | Sound |
|---|---|---|---|---|
| `channelf` | Fairchild Channel F, 1976 | 1.7898 MHz | 264, 60.5 Hz | own loudspeaker, notes die away |
| `channelf2` | Channel F System II, 1979 | 1.7898 MHz | 264, 60.5 Hz | the television's |
| `videoplay` | Saba Videoplay, 1977; also ITT's and Ingelen's Telematch Processor, Nordmende's Teleplay | 2 MHz | 320, 48.8 Hz | own loudspeaker, notes die away |
| `videoplay2` | Saba Videoplay 2 | 1.7734 MHz | 312, 50.8 Hz | the television's |
| `luxor` | Luxor Video Entertainment System, 1978 | 2 MHz | as the Videoplay | as the Videoplay |
| `luxor2` | Luxor Video Entertainment Computer, 1980 | 1.7734 MHz | as the Videoplay 2 | own loudspeaker, steady |
| `grandstand` | Adman Grandstand | 1.7734 MHz | as the Videoplay 2 | the television's |

Every Videocart, Saba's chess, today's cartridges with 2K of RAM and Sean Riddle's collection run. The console's two games,
Hockey and Tennis, are in its ROM.

## 2. What the schematics say

The sources are Fairchild's drawings of the FVE100 board and Luxor's two service manuals, all on
[veswiki](https://channelf.se/veswiki/index.php?title=Schematics). BizHawk's core was the starting point; these are the
differences.

- **A dot is written at the next line's sync pulse**, not when the program asks. The program raises bit 5 of port 0 and drops it; the
  write follows at the pulse, once, with the column, row and colour that the ports hold *then*. This is why Fairchild's own code waits
  after each dot, and why a program that doesn't wait leaves holes.
- **The dots seen** are 6 to 109 of each row's 128: the picture comes two places after the counter, which is blanked from 112 to 8.
- **A row's background** (dots 125 and 126) is latched at the end of each line, so that a row's first line has the background of the
  row above.
- **The tones** are the picture's row counter: rows' bit 1 is about 1000 Hz, bit 2 500 Hz. The "120 Hz" one is bit 3 (250 Hz) for
  as long as bit 5 is set, which is a buzz at the field's rate. The first European consoles have rows of five lines, so theirs are lower:
  781, 391 and 195 Hz.
- **The first consoles' loudspeaker** hangs on a 4.7 uF capacitor, which makes each note die away in some 20 ms. The time constant,
  11.8 ms, comes from the drawing with a gain of 150 for the transistor. BizHawk's was 11.3 ms, by ear.
- **The first European consoles count 320 lines**, 48.8 Hz: the counter goes from row 1 to row 64, at five lines each. Luxor's data
  promise 50 to 52 Hz.

## 3. Controls

| Control | Player 1 (right hand) | Player 2 (left hand) | Gamepad |
|---|---|---|---|
| Forward, Back, Left, Right | arrows | W S A D | the cross or left stick |
| CCW, CW (twist) | N, M | Q, E | LB, RB |
| Push, Pull | Space, B | F, R | A, Y |

The console's TIME, MODE, HOLD and START, which also choose games 1 to 4, are 1, 2, 3 and 4; START is Return too. On the first
gamepad they are X, Back, B and Start. Reset goes back to the start of the cartridge.

## 4. Cartridges

A file of up to 62K, or up to 256K in banks of 8K (`bin`, `rom`, `chf`). Putting one in starts it. Videocarts 10 (Maze) and 18
(Hangman), with 1024 bits of RAM behind two ports, are known by their contents. Every other has 2K of RAM at 2800h and a 3853 with its
timer, as Saba's chess and today's cartridges do; Fairchild's never look there. The chess's light, on while it thinks, is the drive light.

## 5. Checked

`[channelf]`: the time a dot is written, the backgrounds, the notes, the boards, the ROM's games on every model and eleven cartridges.
`tests/roms/channelf`: a program of ours, and a cartridge that tests the RAM and the timer.

## 6. Open

- How the later consoles' chips (9101, 9102, 9111) count: the lines of the European ones, and the third tone. No drawing of
  their insides is known; they are given the first ones' behaviour.
- On a cartridge with a 3853 the XDC instruction swaps the data counter in that chip alone, and the console's two ROMs keep theirs.
  Here all swap.
- The colours are BizHawk's. A measurement of the video levels against the resistors in the drawing would settle them.
