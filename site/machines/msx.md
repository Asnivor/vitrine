<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to use

Check whether the game is for MSX or MSX2. The MSX2 machines run both. Japanese software sometimes needs a Japanese model to show its text, and a few of the last games were written for the MSX2+ or Turbo R.

The C-BIOS models work without any firmware, but only for cartridges. Tapes, disks and BASIC need the ROMs from a real machine.

## Loading by hand

| To do this | Type this |
|---|---|
| List a disk | `FILES` |
| Run a program from disk | `RUN "NAME"` |
| Load a tape saved as text | `RUN "CAS:"` |
| Load a machine code tape | `BLOAD "CAS:",R` |
| Load a tape saved with CSAVE | `CLOAD`, then `RUN` |

If you don't know which kind of tape you have, try them in turn. Cartridges and most game disks start on their own.

## FM music

Many Japanese disk games for the MSX2 have a second, better soundtrack for the FM-PAC, a sound cartridge that few machines came with. To hear it, set **FM-PAC** to "In cartridge slot 2" in the MSX's menu, or start from the preset "Philips NMS 8245 with an FM-PAC". It needs the cartridge's ROM in the firmware folder. The MSX2+ and Turbo R models have the same chip built in, so they play it without the cartridge.

## Mouse

Drawing programs and desktops for the MSX2, such as *EASE*, *Cheese 2* and MSX-View, want a mouse. Set **Mouse** to "In port 1" in the MSX's settings and click the picture to use your own. It takes the place of the joystick in that port.

## If a cartridge doesn't start

Large cartridges contain extra hardware for switching their memory, and there are several kinds. Vitrine normally recognises which one a game needs. If it gets it wrong, choose the mapper yourself in the MSX's menu.
