<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ripping music

Music taken from a game while it runs on its machine.

| File | What it is |
|---|---|
| `rip.*` | starts a medium, tries keys while nothing sounds, and records |
| `vgm_recorder.*` | every write to the sound chips at its exact sample, as VGM |
| `ay_ripper.*` | the routine that plays a tune on a Spectrum, found by watching, as .ay |
| `sid_ripper.*` | the same on a C64, as .sid |

How it works is in [`docs/jukebox.md`](../../../docs/jukebox.md).
