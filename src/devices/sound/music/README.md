<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Music files

The files the jukebox plays: what each says and, for the modules and the logs, the replay of it, a frame or a write at a
time. No chip is here: the jukebox core sends what they give to the shared ones. The media library shows the files with the
same readers (`src/media/contents/music.cpp`).

| Folder | Files | Where it came from |
|---|---|---|
| `ay/` | the ZXAYEMUL `.ay`, read and written | Vitrine's own, from the format's description |
| `sid/` | PSID and RSID, read, and PSID written | Vitrine's own, from HVSC's description |
| `tracker/` | ProTracker 2 and 3, Sound Tracker, E-Tracker | ZXTune (LGPL-3.0-only), see `THIRD-PARTY-NOTICES.md` |
| `vgm/` | VGM logs, squeezed (VGZ) or not | Vitrine's own, from the VGM 1.71 specification |

They were in `src/cores/jukebox`, which keeps their names in its own namespaces. The tests are the jukebox's and
`tests/unit/media/music_tests.cpp`.
