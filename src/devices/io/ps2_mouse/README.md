<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PS/2 mouse

The three-button mouse of a PS/2 port, at the level of its bytes: the self-test, the commands (reset, enable, sample
rate, resolution, scaling, status, remote and wrap modes) and the three-byte reports, as often as its rate allows.
Vitrine's own, from IBM's *PS/2 Hardware Interface Technical Reference*. Used by the Risc PC core's A7000 models.

Scaling is remembered and told, but the movement is not scaled. The machine gives it movement in counts, up being
positive, calls `advance()`, and moves the bytes through its own port.
