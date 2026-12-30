<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Handheld and table-top games with lights

What the games of 1976 to 1982 have in common: one processor with its program inside, lights, a few buttons and a small loudspeaker.
The cores (`tms1000`, `b6000`, `ucom4`, `cop400`, `pic165x`, `mm5799`, `mn1400`, `amis2000`, `mb8841`) bring the processor and a table for each game.

- `handheld.*`: `Game` is that table, and `HandheldMachine` the machine around the processor: buttons and switches on the lines that
  the game asks for, lights, the loudspeaker, settings and state.
- `panel.*`: the picture. The case is drawn by the game's own function; the lights glow on it as bright as they are lit in a frame,
  and dim ones stay apart from bright ones, which the football games need. Buttons and switches can be clicked where they are.
- `shapes.h`: short ways to write the tables.
- `faces.*`: cases and lights that are tables themselves.
- `quizkid_racer.*`, `computerized_arcade.*`: two games that came with two makers' chips, so two cores have them.

A frame is 1/60 s, which is ours: these machines have none. The case is a drawing of ours, not a photograph.
