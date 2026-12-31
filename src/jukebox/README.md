<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Jukebox

Music without the machine's screen: files of tunes played by the cores that play them, and tunes taken out of games. The
readers of the music files are in [`src/devices/sound/music`](../devices/sound/music).

| File | What it is |
|---|---|
| `track.*` | a piece of music: a song in a file, and the core that plays it |
| `player.*` | plays one, with fades and silence at its end |
| `playlist.*` | lists of songs |
| `song_lengths.*` | the High Voltage SID Collection's song lengths |
| `rip/ay_ripper.*` | finds the AY and beeper music that a game plays, and writes an `.ay` |
| `rip/sid_ripper.*` | the same for a C64's SID music |
| `rip/vgm_recorder.*` | records what a machine writes to its sound chips |
| `rip/rip.*` | runs a game to do any of these |

It is described in [`docs/jukebox.md`](../../docs/jukebox.md).
