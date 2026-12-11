<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CTIA and GTIA (C012295)

Atari's colour chip behind ANTIC in the 8-bit computers and the 5200: the colour registers and the priority logic,
the four players and four missiles and their collisions, the GTIA's three extra modes, the joystick triggers and the
console keys.

**Ported from:** Altirra 4.40 by Avery Lee (GPL-2.0-or-later): `src/Altirra/source/gtiatables.cpp` (the priority
logic's equations, as Altirra reads them from the chip, producing the 23 colours and black), `gtia.cpp` (each
register's pipeline delay: colours 1 colour clock after the write, sizes and graphics 3, positions 5; the player
and missile shift registers and their size state machine; the collision registers; VDELAY; the trigger latches;
CONSOL), `gtiarenderer.cpp` (modes 9, 10 and 11: the luminance, the nine colours with their one-clock offset and
playfield mask, the hues). Restructured as Vitrine's own colour-clock renderer: ANTIC writes each line's playfield
codes ahead of the beam and the chip renders up to where the beam is whenever something it shows could change.

## What it does

- **Picture:** colour clocks 34-221 of lines 8-247 (376 by 240 high-resolution pixels), as Atari colour values
  (hue << 4 | luminance), for the machine's palette.
- **Playfield:** low resolution (one colour code a clock) or ANTIC's high resolution (PF2's hue with PF1's
  luminance for each set pixel, two a clock). In GTIA modes the pairs of clocks become four-bit pixels.
- **Players and missiles:** triggered at their positions, 8 (or 2) bits shifted out at 1, 2 or 4 clocks a bit;
  re-triggering and size changes mid-shift follow the state machine; the fifth player (missiles as PF3);
  multicolour players (PRIOR bit 5).
- **Collisions:** missile-playfield, player-playfield, missile-player and player-player, cleared by HITCLR.
- **CTIA:** `set_ctia(true)` ignores PRIOR bits 6-7 (no GTIA modes), as the first 400/800s.
- **Not modelled:** the mode transitions' one-clock artefacts, PAL/NTSC colour artefacting (left to the display).

## Tests

`tests/gtia_tests.cpp`: a player at its position and width, the priority settings, collisions and HITCLR, the GTIA
modes' pixels.
