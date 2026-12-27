# Videoton TV-Computer core

The TVC 64 (BASIC 1.2), TVC 64+ (BASIC 2.1 and 2.2) and the Russian TVC 64+ clone: a Z80 at
3.125 MHz, 64K of RAM and 16K of video RAM (64K in the 64+) paged through four 16K windows by port 2, a 6845 CRTC
in 2-, 4- and 16-colour modes, the TVC's tone generator, a 10 x 8 matrix keyboard with two
joysticks, cassette (`.cas` files, playback and recording), cartridges and the HBF floppy
interface (a WD1793 with its own ROM).

The hardware follows MAME's TVC driver and devices (BSD-3-Clause) and the firmware's own code: see
`docs/tvc.md` and the file headers for the exact files.
