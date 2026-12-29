<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC uPD937

The sound of Casio's Loopy, and before that of its small keyboards: 32 voices that play samples of 12 bits out of a ROM
of 512K. The ROM has the instruments, the zones of the keyboard, the samples and the curves of volume and pitch too.
Programs reach it by MIDI and by the keys of the panel that a keyboard would have: it says nothing until somebody has
pressed ON, and listens to MIDI only after the MIDI key.

`Upd937::run_to()` hands out its samples, 84864 for each second; `receive()` is MIDI and `set_panel()` the keys. A key has
to be held for about two pictures before it is seen.

Ported from Gloopy @ a87f853d21 (GPL-3.0), whose sound is kasami's work of 2023 to 2025. Changes: the filter behind it
(8.2 kHz, Q 1.67) works with whole numbers, so that every system gives the same sound; MIDI comes at the time at which
the serial line has sent it, with no queue.

## Open

- The DEMO key's tune and the rhythms of the EXT key: nobody knows their format yet.
- Pressure on keys, and every controller but the sustain pedal.

Tests: `tests/upd937_tests.cpp`, with a ROM of one square tone.
