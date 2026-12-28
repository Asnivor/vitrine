<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SSP1601, Samsung's signal processor

A port of ares' (`ares/component/processor/ssp1601/`, ISC licence), written as a template over its bus. Its one user is the
Mega Drive's SVP chip, in Virtua Racing's cartridge (`src/cores/megadrive/svp.h`), which has the memories and the external
registers round it.

- 16-bit words; a 32-bit accumulator; two factors, whose product is always there; two memories of 256 words, each with three
  pointers that can go round in a part of it; a stack of six.
- An instruction takes the time of its reads: the bus counts it.
- Left out: the three interrupts. Their vectors are in the SVP's inner ROM, which isn't dumped in the lists; Virtua Racing
  doesn't use them.

Tests: `[ssp1601]`, with the core's.
