<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Oki MSM6295

`Msm6295`: four voices of 4-bit ADPCM from a ROM of up to 256K. The drums and the voices of Capcom's CPS-1 boards, and so
of the CPS Changer (`cpschanger`). Vitrine's own, from Oki's data sheet; the steps are those of [`msm5205`](../msm5205/README.md).

- The machine keeps the time: `sample_clocks()` (132 or 165, by the SS pin) and `sample()`.
- The ROM starts with the phrases' addresses, eight bytes each. A phrase whose end isn't after its start isn't played.
- A voice that plays doesn't take a new phrase until it is stopped or done.
- `sample()` keeps all 12 bits of a voice and adds the four up; the board's filter is the machine's.

Open: how long the chip takes to look a phrase up (the data sheet: a few samples).
