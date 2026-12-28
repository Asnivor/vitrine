<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Vectrex (`vectrex`)

The console of 1982 with its own upright 9-inch tube. The beam is steered by the program, so there are no rows and no dots, only strokes.
GCE sold it in America (`gce`) and Milton Bradley in Europe (`mb`), with a later ROM. *Mine Storm* is in the ROM and starts without a
cartridge.

## The machine

| Address | What |
|---|---|
| 0000-7FFF | cartridge; AnimAction's has 2K of RAM at 2000-27FF, which the core gives it by its title |
| C800-CFFF | 1K of RAM, twice |
| D000-D7FF | 6522 |
| E000-FFFF | ROM |

A 68A09 at 1.5 MHz, a 6522, an AY-3-8912 and an 8-bit converter on the 6522's port A. Port B's bits 1 and 2 choose what the converter is
for while bit 0 is low: the way up, an offset for both ways, the beam's strength, or a sound sample. The way across is always the
converter's. Bits 3 and 4 work the sound chip, bit 5 is the comparator with which a program finds where a stick is, bit 6 a 64K
cartridge's bank, and bit 7 lets the beam run. CA2 brings the beam back to the middle and CB2 lights it.

## The beam

`beam.h` follows it cycle by cycle, in whole numbers. All but the blanking comes 13 cycles late, as in MAME: text and mazes depend on
that. The screen is 35746 units wide and 47662 high, a unit being one of the converter's for a cycle.

What was drawn becomes strokes, each with its light, and `src/devices/video/vector_screen/` makes a picture of them: slow lines are
brighter than fast ones, dots are brightest, and light adds up.

A frame is a refresh. It ends when the program starts the 6522's second timer again, which is how the ROM and almost all games time it:
30000 cycles or a little more, 50 a second. A program that is slower gets longer frames, and one that doesn't use the timer frames of
30000 cycles. So no frame has half a picture, and none is drawn twice.

*Afterglow* shows some of the refresh before as well. The tube's phosphor is faster than that, but the eye isn't.

## Playing

The arrow keys or a gamepad's stick; the four buttons are Z, X, C and V, or X, Y, B and A on a gamepad, with Space for the fourth, which
fires in most games. The second panel has I, J, K, L and 1 to 4.

The second socket takes other things:

- **The light pen** follows the mouse, and its tip is on the tube while the left button is held. The beam passing under it pulls the line
  of the panel's fourth button, which is also the 6522's CA1.
- **The 3D Imager**: goggles with a wheel, half dark and half in three colours, that a motor turns under the program's control. The core
  has the motor, the hole that the program waits for, and the colours, which are not the same for all games. The setting *3D Imager
  shows* gives both eyes' pictures side by side, one of them, red and cyan, or the bare screen.

## Open

- The overlays: coloured sheets that came with the cartridges. They are the makers' artwork, so Vitrine has none; a way to load a
  picture of one's own is missing.
- The motor's strength and the wheel's inertia are MAME's guesses. The beam's sharpness and response are ours, by eye.
- The integrators don't drift, and the levels that the converter leaves behind don't sag.
- Memory in cartridges (the *Animaction* one had some), the VecVoice, VecVox and the one-wire EEPROMs of later cartridges.
- The /FIRQ line, which nothing here pulls.
- A drawing of its case as a bezel.
- The *Spectrum I+*, an advertising display built from it (MAME has it).

## Checked

- `[vectrex]`, `[vector_screen]`; `tests/roms/vectrex`, a ROM of our own.
- The 75 cartridges at hand (local) in both sockets' settings that they need: 73 show their game. *Narrow Escape*, *Crazy Coaster* and
  *3D Mine Storm* give each eye its picture in colour. *Rocket Sledge*, a sample of 3.6K, shows only its title and then works the sound
  chip's port, as if something on it listened. AnimAction needed its RAM, which was added after that and is still to be seen running.

## Sources

MAME's `src/mame/miltonbradley/vectrex*.cpp` (BSD-3-Clause, Mathis Rosenhauer). The ROM's entry points and its timing are as widely
documented; the ROM itself isn't shipped. It is said that its owners let it be copied for uses that make no money, which isn't enough
to go with a GPL program.
