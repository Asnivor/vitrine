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
| P64 reference implementation (C, ported to C++) | VICE 3.10 (vice-emu.sourceforge.io): `src/lib/p64/p64.c`, `p64.h`, by Benjamin 'BeRo' Rosseaux | zlib, `Copyright (c) 2011-2012, Benjamin Rosseaux` (`licenses/p64-zlib.txt`) | `src/devices/storage/floppy/formats/p64/p64.*` (the P64 flux image: its range coder, chunks and GCR conversions) |
| b2 (C++ source, ported) | b2 by Tom Seddon (github.com/tom-seddon/b2): `src/beeb/src/6522.cpp`, `SN76489.cpp`, `teletext.cpp`, `teletext_font.inl`, `VideoULA.cpp`, `adc.cpp`, `MC146818.cpp`, `PCD8572.cpp`, `tube.cpp`, `BBCMicro_Update.inl`, `BBCMicro.cpp`, `type.cpp` | GPL-3.0, Copyright (C) Tom Seddon | `src/devices/io/via6522/*`, `src/devices/sound/sn76489/*`, `src/devices/video/saa5050/*` (the SAA5050 and its hand-drawn character table), `src/devices/io/upd7002/*`, `src/devices/rtc/mc146818/*`, `src/devices/nvram/pcd8572/*`, `src/devices/io/tube/*`, `src/cores/bbcmicro/second_processor.*`, `src/cores/bbcmicro/*` (the Video ULA; the machine's cycle structure, paging and 1 MHz bus) |
| libresidfp (C++ source, ported) | libresidfp by Dag Lem, Antti Lankila and Leandro Nini (github.com/libsidplayfp/libresidfp), `src/` at commit c179138 (2026-10-13): the SID's waveform and envelope generators, filters and their models, DACs, external filter, resamplers and state | GPL-2.0-or-later, Copyright 2011-2026 Leandro Nini, 2007-2010 Antti Lankila, 1999-2004 Dag Lem | `src/devices/sound/sid/residfp/*` (`state_sync.cpp` is Vitrine's own) |
| Freeverb (algorithm and tuning constants, rewritten) | Freeverb by Jezar at Dreampoint (2000), released into the public domain | Public domain | `src/devices/sound/reverb/freeverb.*` (the comb and all-pass structure, its delay lengths and scaling constants) |
| ayumi (a table) | ayumi by Peter Sovietov (github.com/true-grue/ayumi): `ayumi.c`'s `YM_dac_table`, the YM2149's measured DAC levels | MIT, `Copyright (c) Peter Sovietov` (`licenses/ayumi-MIT.txt`) | `src/devices/sound/ay3891x/ay3891x.cpp` (the YM2149's 32 levels, scaled to 16 bits) |
| SAASound (behaviour and tables) | SAASound by Dave Hooper, with Simon Owen (github.com/stripwax/SAASound): `src/SAAFreq.cpp`, `SAANoise.cpp`, `SAAEnv.cpp`, `SAAAmp.cpp`, `SAADevice.cpp` | BSD-3-Clause (`licenses/SAASound-BSD-3-Clause.txt`) | `src/devices/sound/saa1099/*` (the SAA 1099: its envelope shapes, enveloped-level table, noise polynomial and data-buffering rules) |

## Test data (in this repository, not shipped)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| beebjit (C source, ported) | beebjit by Chris Evans (github.com/scarybeasts/beebjit): `intel_fdc.c` (the 8271, from its decapped microcode), `mc6850.c`, `serial_ula.c`, `tape_uef.c`, `disc_fsd.c` | GPL-3.0, Copyright (C) Chris Evans | `src/devices/storage/floppy/controllers/i8271/*`, `src/devices/io/mc6850/*`, `src/devices/storage/tape/formats/uef/*` (the UEF chunks' handling), `src/cores/bbcmicro/machine.cpp` (the Serial ULA), `src/devices/storage/floppy/formats/acorn/acorn_formats.cpp` (FSD) |
| FUSE Z80 test suite (`tests.in`, `tests.expected`) | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net), via floooh/chips-test | GPL-2.0-or-later, Copyright (c) Philip Kendall and the Fuse contributors | `src/devices/cpu/z80/tests/fuse/*` |
| Fuse's tape traps (`tape_load_trap`, `trap_load_block` in `tape.c`), ported to C++ as flash loading | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 1999-2016 Philip Kendall, Darren Salt, Witold Filipczyk; (c) 2015 UB880D; (c) 2016 Fredrick Meunier | `src/cores/zxspectrum/hardware/flash_load.*` |
| Fuse's Interface 1 (`peripherals/if1.c`: its paging, its ULA's ports and the Microdrives), ported to C++ | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 2004-2019 Gergely Szasz, Philip Kendall; (c) 2015 Stuart Brady | `src/cores/zxspectrum/hardware/interface1.*` |
| Fuse's ZX Printer (`printer.c`: `printer_zxp_read`, `printer_zxp_write`, after Ian Collier's xz80), ported to C++ | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 2001-2016 Ian Collier, Russell Marks, Philip Kendall | `src/cores/zxspectrum/hardware/zx_printer.*` |
| Fuse's Multiface One, 128 and 3 (`peripherals/multiface.c`: paging, ports and the red button), ported to C++ | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 2005, 2007-2017 Gergely Szasz; (c) 2017-2021 Fredrick Meunier | `src/cores/zxspectrum/hardware/multiface.*` |
| The Currah MicroSpeech (`bus/spectrum/uspeech.cpp`: its ROM's paging, its addresses and the SP0256's intonation clocks), ported to C++ | MAME, copyright-holders Nigel Barnes and Thomas Busse | BSD-3-Clause (`licenses/MAME-uspeech-BSD-3-Clause.txt`) | `src/cores/zxspectrum/hardware/currah.*` |
| Fuse's loader acceleration (`acceleration_detector`, `do_acceleration`, `check_for_acceleration` in `loader.c`), ported to C++ | Fuse, the Free Unix Spectrum Emulator (fuse-emulator.sourceforge.net) | GPL-2.0-or-later, Copyright (c) 2006 Philip Kendall | `src/cores/zxspectrum/hardware/loader_accel.*` |

## Shipped data files (not compiled into the program)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| Inter typeface (Regular, Medium, SemiBold, Bold, Display Bold) | Inter 4.1 (github.com/rsms/inter, release `v4.1`) | SIL Open Font License 1.1 (`ui/fonts/inter/OFL.txt`) | `ui/fonts/inter/*.ttf` |
| Anton typeface (Regular), unmodified: the bezels' monitor lettering | google/fonts `ofl/anton` (Copyright 2020 The Anton Project Authors) | SIL Open Font License 1.1 (`ui/fonts/anton/OFL.txt`) | `ui/fonts/anton/Anton-Regular.ttf` |
| Photographs of the Spectrum models and the Scorpion ZS-256 (the launcher's model picker), cut out and scaled | Wikimedia Commons: ZXSpectrum48k.jpg and ZX Spectrum128K.jpg by Bill Bertram; Spectrum 128-2 (retouched).jpg by Doppelgangland; Sinclair ZX Spectrum +2 (black) (RetroMadrid 2018).jpg by AUIC; ZX Spectrum Plus3.jpeg by Frode Tennebø; Плата компютера Scorpion ZS-256 Turbo.jpg by Vinxru | CC BY-SA 2.5 (Bertram's), CC BY-SA 4.0 (Vinxru's) and public domain (the others); each file's source, author and licence are in `ui/models/README.md` | `ui/models/zxspectrum/*.png` |
| A photograph of the SAM Coupé (the launcher's model picker), cut out and scaled | Wikimedia Commons: SAM Coupé (white bg and shadow).jpg by Simon Owen | CC BY-SA 3.0; source, author and licence in `ui/models/README.md` | `ui/models/samcoupe/*.png` |
| Photographs of the Amstrad CPC models and the GX4000 (the launcher's model picker), cut out and scaled | Wikimedia Commons: Amstrad CPC464.jpg by Bill Bertram; Ordinateur Amstrad CPC664 (51257567263).jpg by Frédéric Bisson; Amstrad CPC 6128 solo macchina.jpg by A7N8X; Amstrad 6128Plus (54848973881).jpg by Thomas Vogt; Amstrad-GX4000-Console-FL.jpg by Evan-Amos | CC BY-SA 2.5 (Bertram's), CC BY 2.0 (Bisson's), CC BY 4.0 (Vogt's), CC0 (A7N8X's) and public domain (Evan-Amos's); each file's source, author and licence are in `ui/models/README.md` | `ui/models/amstradcpc/*.png` |
| Photographs of the Commodore 64, C64C and C64GS (the launcher's model picker), cut out and scaled | Wikimedia Commons: Commodore-64-Computer-FL.png and C64GS-Console-Set.jpg by Evan-Amos; Commodore 64C vista dall'alto.jpg by A7N8X | Public domain (the C64's), CC BY-SA 3.0 (the C64GS's) and CC0 (A7N8X's); each file's source, author and licence are in `ui/models/README.md` | `ui/models/c64/*.png` |
| Commodore 1541-II drive sounds, cut, noise-reduced and levelled | "C64 Floppy Sounds" by Oliver, Trackers-World.net (twdotnet.de/wp/2016/11/c64-floppy-sounds/): recordings of an original 1541-II | CC BY 4.0; source, licence and what was changed in `sounds/README.md`; made by `tools/generators/cut_drive_sounds_1541.py` | `sounds/1541/*.wav` |
| The SP0256 microsequencer's data-format tables | MAME `src/devices/sound/sp0256.cpp`, copyright-holders Joseph Zbiciak and Tim Lindner | BSD-3-Clause (`licenses/MAME-sp0256-BSD-3-Clause.txt`) | `src/devices/sound/sp0256/sp0256.cpp` (`kDataFormat`, `kDataFormatIndex`) |
| Drive sounds of a 3" drive (motor start, loop and stop; head step), cut from "CPC6128 loading Turbo Esprit from floppy disk" | Wikimedia Commons, by Morn (commons.wikimedia.org/wiki/File:CPC6128_loading_Turbo_Esprit_from_floppy_disk.flac) | CC BY-SA 4.0 (`sounds/README.md`) | `sounds/3inch/*.wav` |
| Drive sounds of a 3.5" drive (motor start, loop and stop; head step), cut from "Amiga 2000 loading Lotus Turbo Challenge 2 from floppy disk" | Wikimedia Commons, by Morn (commons.wikimedia.org/wiki/File:Amiga_2000_loading_Lotus_Turbo_Challenge_2_from_floppy_disk.flac) | CC BY-SA 4.0 (`sounds/README.md`) | `sounds/3.5inch/*.wav` |
| MEGA65 Open ROMs (C64 KERNAL, BASIC, character set: binaries, shipped as firmware data) | github.com/MEGA65/open-roms, `bin/` at commit f9a1bab1 (2021-08-24); © Paul Gardner-Stephen 2019, Roman Standzikowski 2019-2021; some BASIC files © Microsoft Corporation | LGPL-3.0-or-later; MIT for the Microsoft BASIC files (`firmware/c64/open-roms/LICENSE`, `COPYING`, `COPYING.LESSER`) | `firmware/c64/open-roms/*.rom` (the C64's fallback when no original ROMs are found; `firmware/c64/README.md`) |
| CPCEC's fast tape loader patterns (`z80_tape_fastload` in `cpcec.c`) and its pattern matcher (`fasttape_test` in `cpcec-k7.h`), as test data naming the loaders' edge loops | CPCEC by CNGSOFT (cngsoft.no-ip.org; mirrored at github.com/cpcitor/cpcec) | GPL-3.0-or-later, Copyright (C) CNGSOFT (César Nicolás-González) | `src/cores/amstradcpc/tests/cpcec_loaders.h` |
| VirtualC64's VIC-II and CIA (the cycle tables, register pipelines, drawing, sprites; the CIA's delay pipeline after Wolfgang Lorenz) | VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64), `VCCore/Components/VICII/*`, `VCCore/Components/CIA/*`, `VCCore/Infrastructure/TimeDelayed.h` | GPL-3.0-or-later (dual-licensed with MPL-2.0; taken under the GPL), Copyright (C) Dirk W. Hoffmann | `src/devices/video/vic2/vic2.*`, `src/devices/io/cia6526/*` |
| VIC-II Kawari's composite sync and blanking (the line sync, the equalising and broad pulses' positions, the visible window, per VIC-II revision), as timing constants | VIC-II Kawari by Randy Rossi (github.com/randyrossi/vicii-kawari), `hdl/comp_sync.v`, `hdl/equalization.v`, `hdl/serration.v`, `hdl/raster.v` | GPL-3.0, Copyright (c) 2022 Randy Rossi | `src/cores/c64/c64.cpp` (`vic_sync`) |
| VICE's VIC-II colour measurements and decoding (Marko Mäkelä's luma voltages, Tobias's chroma, the YUV/YIQ matrices); its CIA serial shift register model | VICE (github.com/VICE-Team/svn-mirror), `vice/src/vicii/vicii-color.c`, `vice/src/video/video-color.c`, `vice/src/core/ciacore.c` | GPL-2.0-or-later, Copyright (C) John Selck, Philip Timmermann and the VICE team | `src/devices/video/vic2/vic2_palette.*`; the colour matrices in `src/devices/video/tv_decoder/*`; the shift register in `src/devices/io/cia6526/cia6526.cpp` |
| VICE's REU (the 8726 REC's registers, its transfers and their 17xx quirks, the 1764's power-on RAM pattern) | VICE (github.com/VICE-Team/svn-mirror), `vice/src/c64/cart/reu.c`, `vice/src/ram.c` (`ram_init_with_pattern`) | GPL-2.0-or-later, Copyright (C) Andreas Boose, Spiro Trikaliotis, Jouko Valta, Richard Hable, Ettore Perazzoli and the VICE team | `src/cores/c64/reu.*` |
| VICE's Action Replay, Atomic Power, Final Cartridge III, Retro Replay and Super Snapshot 5 (their registers, RAM, and the freeze sequence) | VICE (github.com/VICE-Team/svn-mirror), `vice/src/c64/cart/actionreplay.c`, `vice/src/c64/cart/atomicpower.c`, `vice/src/c64/cart/final3.c`, `vice/src/c64/cart/retroreplay.c`, `vice/src/c64/cart/supersnapshot.c`, `vice/src/c64/cart/c64cart.c` | GPL-2.0-or-later, Copyright (C) Andreas Boose, groepaz and the VICE team | `src/cores/c64/freezer.cpp` |
| VICE's GeoRAM (its window and page registers, the power-on pattern) | VICE (github.com/VICE-Team/svn-mirror), `vice/src/c64/cart/georam.c`, `vice/src/ram.c` (`ram_init_with_pattern`) | GPL-2.0-or-later, Copyright (C) Marco van den Heuvel and the VICE team | `src/cores/c64/georam.*` |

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
