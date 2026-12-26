<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# LK201

`Lk201` is Digital's keyboard of 1982, of the VT220, the Rainbow, the Professional and later machines. It talks to its
machine over a serial line at 4800 baud, a byte a key, and takes commands the other way.

- **Keys** are in 14 divisions. Each works in one of three ways, which the machine can change: a code when pressed; the
  same, and a metronome (`B4h`) again and again while held; or a code when pressed and another when let go (`B3h` when no
  other key of the kind is down).
- **Repeating** has four sets of a delay and a rate that the machine sets. When another key came between, the key's own
  code goes again before its metronomes.
- **Commands**: the lamps, the bell and the clicks with their volumes, repeating on and off, stopping and going on, its
  identity, a test, and the defaults. It answers those that Digital's manual says it answers, and a wrong one with `B6h`.
- **Stopped** (`89h`) it keeps four codes. It says `B5h` afterwards when more were lost.
- **The caller** gives `clock()` a bit's time at a time, `set_keys` what is down, and takes the bytes with `take_sent`.

The keys are looked at every 8.33 ms, and the test at power-on takes 65 ms (the manual promises 70 at most). A sound is a
2 kHz tone: 2 ms for a click, 125 for the bell.

Written for Vitrine from Digital's descriptions (the VT220 and Rainbow manuals); nothing is ported. The Rainbow's
self-test and its programs talk to it. The tests are in `tests/`.
