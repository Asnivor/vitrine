<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to use

Start with the Model B, which is what most games were written for. The Master 128 has more memory and its own software, but some older protected games won't run on it.

## Loading by hand

| To do this | Type this |
|---|---|
| Start a disc that boots itself | Hold Shift and press Break |
| List a disc | `*CAT` |
| Run a BASIC program | `CHAIN "NAME"` |
| Run a machine code program | `*RUN NAME` |
| Load a tape | `*TAPE`, then `CHAIN ""` and press Play |

## Disc images

An `.ssd` file is a single-sided disc and a `.dsd` is a double-sided one. The `.adf` and `.adl` types are for the ADFS filing system, which is built into the Master. If a protected disc doesn't work, change **Disc interface** to Acorn 8271. That was the original disc controller, and some protection schemes only work with it.

Many games were copied to disc for Watford Electronics' disc system and stop with "Bad command" on Acorn's. When you start such a game from the game list or by dropping its file, Vitrine fits Watford's for you. Otherwise choose **Model B with Watford's disc system**. It needs Watford's ROM.
