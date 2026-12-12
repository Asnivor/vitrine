<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VIC (6560 / 6561)

MOS's Video Interface Chip, the VIC-20's: the 6560 (NTSC) and the 6561 (PAL). Its picture, its four voices, its
light pen latch and its two pot registers.

**Ported from:** MAME's `src/devices/sound/mos6560.cpp` and `mos6560.h` by Curt Coder (BSD-3-Clause,
`licenses/MAME-mos6560-BSD-3-Clause.txt`), at commit f1a19821 (2026-10-15), whose cycle model follows VICE's: the
raster state machine (the screen origin's compare, the vertical and horizontal flip-flops, the start delay), the
video matrix counter (with its wrap when a fetch runs on past the line's end), the two-cycle fetch and the shifter's
two-cycle load delay, the colour registers' timing, the 6560's interlace and its raster register's 37-cycle lead, the
light pen latch and the sound generators. The DAC's measured curve is VICE's (`src/vic20/vic20sound.c`, by Rami
Rasanen and Ville-Matias Heikkila, GPL-2.0-or-later). The colours (`vic6560_palette.*`) are VICE's
(`src/vic20/vic-color.c`: Tobias's measurements of a 6561-101, odd and even lines; the hand-tuned 6560 table) decoded
as `video/vic2`'s are.

## The model

- **A cycle a `tick()`:** the chip's Phi1. The machine runs it before the CPU's Phi2 access each cycle, so a
  register written in a cycle is seen by the next tick (VICE's order: the CPU's access, then `vic_cycle()`).
- **The fetch:** after the X origin matches the cycle (`$9000`), four cycles of start delay, then alternately the
  video matrix byte (with the colour RAM's nibble beside it, the chip's D8-D11) and the character generator's byte,
  `$9002` columns of them. An empty page of the bus reads what the bus last carried, but for the colour RAM's pull
  on its upper bits (VICE's v-bus); the machine tells the chip about the CPU's accesses on its bus (`cpu_bus`).
- **The picture:** four pixels a cycle into a frame buffer of colour indices, column `4 * (cycle - 7)` (MAME's
  coordinates: the character at origin X starts at pixel 4X). The frame is whole seven cycles into the next one; two
  buffers alternate.
- **Sound:** each voice's 7-bit counter counts up to 127, clocked every 16, 8, 4 and 2 cycles (bass, alto,
  soprano, noise), and reloads with its register's low seven bits plus one; each overflow clocks its 8-bit shift
  register (a Johnson counter: in goes the top bit inverted while the voice is on). The noise voice's shift register
  is clocked by the rising edge of a 16-bit LFSR's bit 0. The voices on and the volume pick the DAC's level
  (`(on x 7 + 1) x volume` into VICE's curve); each change goes into a `StereoSynth` at its cycle.
- **Pots:** latched from the machine's inputs every 512 cycles (VICE's sampling, without its random fuzz).

## Tests

`tests/vic6560_tests.cpp`: the frame lengths, the raster register (and the 6560's lead), the KERNAL's screen drawn
where the origin puts it (hires, multicolour, reverse), a colour write's timing to the pixel, the voices' periods and
the noise, the DAC, the synth's samples, the light pen's latch, interlace, a state round trip and the palettes.

## Not modelled

- The pot registers' analogue noise (VICE adds a random error; a random number has no place in a deterministic
  core).
- What the chip outputs during its own blanking and sync (it is documented nowhere; the core draws its own sync).
