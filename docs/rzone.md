<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tiger R-Zone (`rzone`)

Tiger's console of 1995, the wrong way round: each cartridge has the processor, the loudspeaker's signal and the liquid crystal
display, and the console has the buttons, a lamp, the loudspeaker and a polarizing filter. It is the third core over the machine of
[gamewatch.md](gamewatch.md), in `src/cores/lcdgames/`.

## Models

A cartridge needs its program, a drawing of its display and sometimes a melody, so that each is a model, as in
[lcdgames.md](lcdgames.md). Three have been dumped.

| Model | Game | Year | Chip | How it uses its socket |
|---|---|---|---|---|
| `rzbatfor` | Batman Forever | 1995 | SM512 | S1 load, S2 clock, S3 and R sound, S4 lamp |
| `rztoshden` | Battle Arena Toshinden | 1996 | SM510 | R1 sound, R2 load, S1 lamp, S2 clock |
| `rzindy500` | Indy 500 | 1996 | SM510 | the same |

## The consoles

- HeadGear (1995) is worn on the head, and shows red figures on black in a mirror before the right eye. The X.P.G. (1997) is a handheld
  that shows them in the same way.
- The SuperScreen (1996) has its filter turned, so that the figures are dark.

They play the same cartridges, and nothing but the picture differs. The core has them as a setting for the picture, `console`, which
can be changed while a game runs. A fourth, the DataZone (1997), is an organizer with a SuperScreen in it, and isn't here.

## The console's side

A 74165 holds fourteen buttons. While its load input is low it follows them; each rising edge at its clock then brings the next one
to the cartridge's input K1. In order: Power On, Up, Right, Left, Down, A, B, C, D, Sound, Select, Power Off, Pause, Start. The
wiring is MAME's (hap, Sean Riddle).

The lamp is switched quickly while a program reads the buttons, as they share pins. We let it glow on for 30 ms, as MAME does.

## Checked

- `tests/roms/rzone` has a program of ours for each of the two sorts of cartridge.
- `[rzone]` runs the three games with their own programs.

## Open

- The colours of both pictures are by eye, and so is how bright the figures are without the lamp.
- The optional sheets behind the SuperScreen's display.
