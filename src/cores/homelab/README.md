<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HomeLab and BraiLab

The HomeLab 2, 3 and 4 of József and Endre Lukács, and the BraiLab 4, which speaks. How they work, what runs and what is
open: [`docs/homelab.md`](../../../docs/homelab.md).

| File | What it is |
|---|---|
| `homelab.cpp` | The core's factory: models and settings |
| `common.cpp` | What every model has: the ROMs, the cassette, the speaker, the services |
| `homelab2.cpp` | The HomeLab 2, whose processor makes the picture |
| `homelab3.cpp` | The HomeLab 3 and 4 and the BraiLab 4 |
| `keyboard.cpp` | Each model's keys and their contacts |

The speech chip is `devices/sound/mea8000` and the tapes `devices/storage/tape/formats/homelab_htp`.

## Where it comes from

Written for Vitrine from what the ROMs do (their keyboard decoders, tape routines and picture routines were read), and from
facts in MAME's driver (`src/mame/homelab/homelab.cpp`, BSD-3-Clause, linuxforum5, Miodrag Milanovic, Robbbert).

## Tests

`tests/homelab_tests.cpp`, which need the ROMs of `tests/data/local`, and the test ROMs in `tests/roms/homelab`.
