# Third-party notices

Vitrine is licensed under GPL-3.0-or-later (see `LICENSE`). It incorporates, links or ships the
components listed below, each under its own licence. See `docs/licensing.md` for the policy.

## Vendored source (in this repository)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| BizHawk (C# source, ported to C++) | BizHawk `src/` | MIT, `Copyright (c) BizHawk team` (`licenses/BizHawk-MIT.txt`) | `src/host/audio_rate_controller.*` (SoundOutputProvider), `src/host/rewind/rewinder.*` (ZwinderBuffer design), `src/host/movie/input_log.*` (Bk2MnemonicLookup, Bk2 log format), `src/host/movie/movie_session.*` (MovieSession behaviour), `src/host/avdump/av_dump.*` (VideoStretcher), `src/devices/cpu/z80/**` (Z80AOpt CPU and its FUSE test runner), `src/devices/storage/floppy/tests/{upd765_fdc,upd765_command_set,wd1793}_tests.cpp` (the floppy controller tests). ZXHawk/CPCHawk code is the user's own work. |
| RmlUi SDL3 platform layer and SDL_GPU renderer | RmlUi 6.3, `Backends/` (github.com/mikke89/RmlUi, tag `6.3`) | MIT (`external/rmlui_sdl_gpu/LICENSE.txt`) | `external/rmlui_sdl_gpu/**` |
| ZXTune (C++ source, ported) | ZXTune by Vitamin/CAIG (github.com/vitamin-caig/zxtune): `src/formats/chiptune/aym/protracker3_compiled.cpp`, `protracker3_detail.h`, `protracker2.cpp`, `soundtracker_compiled.cpp`, `soundtracker.h`, `src/module/players/aym/vortex.cpp`, `protracker2.cpp`, `soundtracker.cpp`, `aym_base_track.cpp`, `freq_tables.cpp`; `src/formats/chiptune/saa/etracker.cpp`, `src/module/players/saa/etracker.cpp`, `saa_base.cpp` | LGPL-3.0 | `src/cores/jukebox/pt3.*` (the ProTracker 3 reader and player: its per-line logic, frequency and volume tables), `src/cores/jukebox/tracker.*` (the ProTracker 2 and Sound Tracker readers and players), `src/cores/jukebox/etracker.*` (the E-Tracker reader and player for the SAA 1099) |
| floooh/chips `m6502.h` (C, ported to C++) | chips by Andre Weissflog (github.com/floooh/chips): `chips/m6502.h`, the generated cycle-stepped 6502 | zlib, `Copyright (c) 2018 Andre Weissflog` (`licenses/floooh-chips-zlib.txt`) | `src/devices/cpu/m6502/m6502.h`, `m6502_nmos.inl` (converted by `tools/porting/convert_m6502.py`), `m6502_cmos.inl` (generated from it by `tools/porting/gen_m6502_cmos.py`) |
| b2 (C++ source, ported) | b2 by Tom Seddon (github.com/tom-seddon/b2): `src/beeb/src/6522.cpp`, `SN76489.cpp`, `teletext.cpp`, `teletext_font.inl`, `VideoULA.cpp`, `adc.cpp`, `MC146818.cpp`, `PCD8572.cpp`, `tube.cpp`, `BBCMicro_Update.inl`, `BBCMicro.cpp`, `type.cpp` | GPL-3.0, Copyright (C) Tom Seddon | `src/devices/io/via6522/*`, `src/devices/sound/sn76489/*`, `src/devices/video/saa5050/*` (the SAA5050 and its hand-drawn character table), `src/devices/io/upd7002/*`, `src/devices/rtc/mc146818/*`, `src/devices/nvram/pcd8572/*`, `src/devices/io/tube/*`, `src/cores/bbcmicro/second_processor.*`, `src/cores/bbcmicro/*` (the Video ULA; the machine's cycle structure, paging and 1 MHz bus) |
| Freeverb (algorithm and tuning constants, rewritten) | Freeverb by Jezar at Dreampoint (2000), released into the public domain | Public domain | `src/devices/sound/reverb/freeverb.*` (the comb and all-pass structure, its delay lengths and scaling constants) |
| SAASound (behaviour and tables) | SAASound by Dave Hooper, with Simon Owen (github.com/stripwax/SAASound): `src/SAAFreq.cpp`, `SAANoise.cpp`, `SAAEnv.cpp`, `SAAAmp.cpp`, `SAADevice.cpp` | BSD-3-Clause (`licenses/SAASound-BSD-3-Clause.txt`) | `src/devices/sound/saa1099/*` (the SAA 1099: its envelope shapes, enveloped-level table, noise polynomial and data-buffering rules) |

## Test data (in this repository, not shipped)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| beebjit (C source, ported) | beebjit by Chris Evans (github.com/scarybeasts/beebjit): `intel_fdc.c` (the 8271, from its decapped microcode), `mc6850.c`, `serial_ula.c`, `tape_uef.c`, `disc_fsd.c` | GPL-3.0, Copyright (C) Chris Evans | `src/devices/storage/floppy/controllers/i8271/*`, `src/devices/io/mc6850/*`, `src/devices/storage/tape/formats/uef/*` (the UEF chunks' handling), `src/cores/bbcmicro/machine.cpp` (the Serial ULA), `src/devices/storage/floppy/formats/acorn/acorn_formats.cpp` (FSD) |
| FUSE Z80 test suite (`tests.in`, `tests.expected`) | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net), via floooh/chips-test | GPL-2.0-or-later, Copyright (c) Philip Kendall and the Fuse contributors | `src/devices/cpu/z80/tests/fuse/*` |
| Fuse's tape traps (`tape_load_trap`, `trap_load_block` in `tape.c`), ported to C++ as flash loading | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 1999-2016 Philip Kendall, Darren Salt, Witold Filipczyk; (c) 2015 UB880D; (c) 2016 Fredrick Meunier | `src/cores/zxspectrum/hardware/flash_load.*` |
| Fuse's loader acceleration (`acceleration_detector`, `do_acceleration`, `check_for_acceleration` in `loader.c`), ported to C++ | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 2006 Philip Kendall | `src/cores/zxspectrum/hardware/loader_accel.*` |

## Shipped data files (not compiled into the program)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| Inter typeface (Regular, Medium, SemiBold, Bold, Display Bold) | Inter 4.1 (github.com/rsms/inter, release `v4.1`) | SIL Open Font License 1.1 (`ui/fonts/inter/OFL.txt`) | `ui/fonts/inter/*.ttf` |
| Anton typeface (Regular), unmodified: the bezels' monitor lettering | google/fonts `ofl/anton` (Copyright 2020 The Anton Project Authors) | SIL Open Font License 1.1 (`ui/fonts/anton/OFL.txt`) | `ui/fonts/anton/Anton-Regular.ttf` |
| Photographs of the Spectrum models and the Scorpion ZS-256 (the launcher's model picker), cut out and scaled | Wikimedia Commons: ZXSpectrum48k.jpg and ZX Spectrum128K.jpg by Bill Bertram; Spectrum 128-2 (retouched).jpg by Doppelgangland; Sinclair ZX Spectrum +2 (black) (RetroMadrid 2018).jpg by AUIC; ZX Spectrum Plus3.jpeg by Frode Tennebø; Плата компютера Scorpion ZS-256 Turbo.jpg by Vinxru | CC BY-SA 2.5 (Bertram's), CC BY-SA 4.0 (Vinxru's) and public domain (the others); each file's source, author and licence are in `ui/models/README.md` | `ui/models/zxspectrum/*.png` |
| A photograph of the SAM Coupé (the launcher's model picker), cut out and scaled | Wikimedia Commons: SAM Coupé (white bg and shadow).jpg by Simon Owen | CC BY-SA 3.0; source, author and licence in `ui/models/README.md` | `ui/models/samcoupe/*.png` |
| Photographs of the Amstrad CPC models and the GX4000 (the launcher's model picker), cut out and scaled | Wikimedia Commons: Amstrad CPC464.jpg by Bill Bertram; Ordinateur Amstrad CPC664 (51257567263).jpg by Frédéric Bisson; Amstrad CPC 6128 solo macchina.jpg by A7N8X; Amstrad 6128Plus (54848973881).jpg by Thomas Vogt; Amstrad-GX4000-Console-FL.jpg by Evan-Amos | CC BY-SA 2.5 (Bertram's), CC BY 2.0 (Bisson's), CC BY 4.0 (Vogt's), CC0 (A7N8X's) and public domain (Evan-Amos's); each file's source, author and licence are in `ui/models/README.md` | `ui/models/amstradcpc/*.png` |
| The SP0256 microsequencer's data-format tables | MAME `src/devices/sound/sp0256.cpp`, copyright-holders Joseph Zbiciak and Tim Lindner | BSD-3-Clause (`licenses/MAME-sp0256-BSD-3-Clause.txt`) | `src/devices/sound/sp0256/sp0256.cpp` (`kDataFormat`, `kDataFormatIndex`) |
| Drive sounds of a 3" drive (motor start, loop and stop; head step), cut from "CPC6128 loading Turbo Esprit from floppy disk" | Wikimedia Commons, by Morn (commons.wikimedia.org/wiki/File:CPC6128_loading_Turbo_Esprit_from_floppy_disk.flac) | CC BY-SA 4.0 (`sounds/README.md`) | `sounds/3inch/*.wav` |
| Drive sounds of a 3.5" drive (motor start, loop and stop; head step), cut from "Amiga 2000 loading Lotus Turbo Challenge 2 from floppy disk" | Wikimedia Commons, by Morn (commons.wikimedia.org/wiki/File:Amiga_2000_loading_Lotus_Turbo_Challenge_2_from_floppy_disk.flac) | CC BY-SA 4.0 (`sounds/README.md`) | `sounds/3.5inch/*.wav` |

## Libraries linked via vcpkg (`vcpkg.json`)

| Component | Licence | Used for |
|---|---|---|
| SDL3 | zlib | window, input, audio, GPU (GUI) |
| SDL3_image | zlib | UI image loading (GUI) |
| libpng | libpng licence | PNG decoding, via SDL3_image (GUI) |
| zlib | zlib | compression, via libpng/FreeType (GUI) |
| RmlUi | MIT | user interface (GUI) |
| FreeType | FreeType License (FTL) | font rendering, via RmlUi (GUI) |
| Dear ImGui | MIT | debug tool windows (GUI) |
| bzip2, Brotli | bzip2 licence, MIT | via FreeType (GUI) |
| robin-hood-hashing, itlib | MIT | via RmlUi (GUI) |
| nlohmann/json | MIT | settings JSON, run records |
| zstd | BSD-3-Clause | savestate and rewind compression |
| curl (libcurl) | curl licence (MIT-style) | artwork downloads from ZXInfo / Spectrum Computing |
| OpenSSL | Apache-2.0 | TLS for libcurl on Linux (Windows uses its own Schannel) |
| libjpeg-turbo | IJG, BSD-3-Clause, zlib | JPEG decoding, via SDL3_image (GUI): box art and media scans |
| miniz | MIT | zip files: savestates, movies, media archives |
| Lua | MIT | the Lua 5.4 scripting engine |
| sol2 | MIT | Lua bindings |
| Asio (standalone) | BSL-1.0 | the remote-control TCP server |
| D-Bus | AFL-2.1 OR GPL-2.0-or-later (used under GPL-2.0-or-later) | via SDL3 on Linux (GUI) |
| SDL_shadercross, with SPIRV-Cross and DirectXShaderCompiler | zlib; Apache-2.0; NCSA/MIT | build-time shader compiler only: not linked or shipped |
| Catch2 | BSL-1.0 | tests only, not distributed |
