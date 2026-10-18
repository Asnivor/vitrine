# Jukebox

One core that plays music for every sound chip Vitrine has (design: docs/jukebox.md). It was `aymusic`
until 2026-10-18; that id still finds it.

| File | What | Origin |
|---|---|---|
| `jukebox.*` | The core: a flat 64K Z80 machine for `.ay` files (Spectrum and CPC buses), tracker modules, VGM logs; the visualiser; the mix and reverb settings | Vitrine; the `.ay` player procedure after aylet and Project AY's ZXAYEMUL notes |
| `ay_file.*` | The `.ay` (ZXAYEMUL) reader and writer | Vitrine, from the format's description |
| `pt3.*`, `tracker.*` | ProTracker 3, ProTracker 2 and Sound Tracker players | ZXTune (LGPL-3.0), see THIRD-PARTY-NOTICES.md |
| `etracker.*` | E-Tracker modules for the SAA 1099 (the SAM's tracker), known by their signature | ZXTune (LGPL-3.0), see THIRD-PARTY-NOTICES.md |
| `vgm.*` | VGM/VGZ register logs: the AY and the SAA 1099 | Vitrine, from the VGM 1.71 specification |
| `pixel_font.h` | The visualiser's font | Vitrine |

The chips are the shared devices (`devices/sound/ay3891x`, `saa1099`, `beeper`), so a tune sounds as
it does in the machine. The reverb is `devices/sound/reverb`.

Tests: `tests/` (`[jukebox]`, `[vgm]`, `[etracker]`, `[reverb]`; the local archives are hidden tags).
