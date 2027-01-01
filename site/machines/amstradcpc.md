<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to use

The CPC 472 is the 464 as it was first sold in Spain. Early ones have a British keyboard and BASIC 1.1, later ones an Ñ key. The Spanish keyboard needs the Spanish ROM, which doesn't come with Vitrine.

The 6128 runs nearly all disc software. Go back to the 464 for early games that won't work on it. Cartridge images (`.cpr`) need one of the Plus machines or the GX4000 console.

## Loading by hand

| To do this | Type this |
|---|---|
| List a disc | `CAT` |
| Run a program from disc | `RUN "NAME"` |
| Start CP/M, or a disc that boots | `¦CPM` |
| Load a tape on the 464 or 472 | `RUN "`, then press Play |
| Load a tape on the 664 or 6128 | `¦TAPE` first, then the same |

The `¦` character is Shift and `@`.

## The mouse

*AMX Art*, *Stop Press* and some other programs use the AMX mouse. Switch on **AMX mouse** in the machine's settings before you start one. The left button is the one these programs call Execute, the middle one is Move and the right one is Cancel.

## Demos that look wrong

Amstrad used several versions of the CRTC, the chip that controls the screen timing, and demos often only work properly on one of them. If a demo's picture is broken, change **CRTC type**. Types 0 and 1 are the most common.
