<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pico

Sega's Pico of 1993, a learning computer with books for cartridges, and Yamaha's Copera of the same kind.

| File | What it is |
|---|---|
| `pico.*` | the whole machine, built from a Mega Drive's processor and picture chip: the pen, the pages, the sampled sound |

It is built from these parts of `src/devices/`: [`sound/sega315_5641`](../../devices/sound/sega315_5641),
[`sound/sn76489`](../../devices/sound/sn76489), [`sound/ym7128`](../../devices/sound/ym7128),
[`sound/ymopl`](../../devices/sound/ymopl), [`sound/ymz263`](../../devices/sound/ymz263),
[`video/sega315_5313`](../../devices/video/sega315_5313).

It shares code with these cores: [`megadrive`](../../cores/megadrive).

Parts follow ares (`620acad1fa`), MAME (`db241df3f0`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/pico.md`](../../../docs/pico.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/pico`](../../../tests/roms/pico).
