# MSX firmware

The MSX makers' own BIOS and MSX BASIC ROMs are copyright and are **not** shipped: the firmware manager finds them
where the user puts them (`msx.bios_eu`, `msx.bios_us`, `msx.bios_jp`; the known dumps are listed in the core).

What ships is the fallback the core uses when no original is found: **C-BIOS**, a free BIOS for MSX emulators by the
C-BIOS team, written from the MSX standard's documentation. It starts cartridges (ROMs) but has no BASIC, so tapes,
which need BASIC, can't be loaded with it. Like all firmware here, these files are data shipped alongside Vitrine,
resolved by the firmware manager and never compiled in. A packager who cannot ship them can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `cbios_main_msx1.rom` | C-BIOS 0.29a, MSX1, international, 60 Hz | 32768 | `2f997e8a57528518c82ab3693fdae243dbbcc508` |
| `cbios_main_msx1_eu.rom` | C-BIOS 0.29a, MSX1, European, 50 Hz | 32768 | `baf2e9c69252fd9b350b488d89c71887b9d05eec` |
| `cbios_main_msx1_jp.rom` | C-BIOS 0.29a, MSX1, Japanese, 60 Hz | 32768 | `933719a975a62395068b0a251dd4395b67217630` |
| `cbios_logo_msx1.rom` | C-BIOS 0.29a's logo ROM (16K at &8000 in slot 0) | 16384 | `9fbbe400dbaf186aeba42e170d9424b032412c42` |

**Where from:** `cbios-0.29a.zip` from cbios.sourceforge.net (its `roms/` folder), unmodified.

**Licence:** BSD 2-clause, as `doc/cbios.txt` in the release states:

> Copyright (c) 2002-2005 BouKiCHi. All rights reserved.
> Copyright (c) 2003 Reikan. All rights reserved.
> Copyright (c) 2004-2006,2008-2010 Maarten ter Huurne. All rights reserved.
> Copyright (c) 2004-2006,2008-2011 Albert Beevendorp. All rights reserved.
> Copyright (c) 2004-2005 Patrick van Arkel. All rights reserved.
> Copyright (c) 2004,2010-2011 Manuel Bilderbeek. All rights reserved.
> Copyright (c) 2004-2006 Joost Yervante Damad. All rights reserved.
> Copyright (c) 2004-2006 Jussi Pitkänen. All rights reserved.
> Copyright (c) 2004-2007 Eric Boon. All rights reserved.
>
> Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
> following conditions are met:
> 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
>    following disclaimer.
> 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
>    following disclaimer in the documentation and/or other materials provided with the distribution.
>
> THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
> TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL
> THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
> BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
> INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
> (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
> POSSIBILITY OF SUCH DAMAGE.

The same text is in `licenses/C-BIOS-BSD-2-Clause.txt`, which the packages carry.

**Compatibility:** C-BIOS aims at running cartridges, not at being Microsoft's BIOS. A game that calls into the
middle of the original BIOS, or needs BASIC, won't run on it. The core says when it falls back to C-BIOS.

## MSX2 and MSX2+

From the same C-BIOS 0.29a archive and licence, unmodified.

| ID | File | SHA-1 |
|---|---|---|
| msx.cb2eu | cbios_main_msx2_eu.rom | d6aad8b5f84fe1dcd3f9018b81aa0ff3e30e4886 |
| msx.cb2jp | cbios_main_msx2_jp.rom | 47cc280f0d8b0611fdb1069e6fd7b854cae93546 |
| msx.cbplus | cbios_main_msx2+.rom | eedb8e7fa7a3add746b76a87077b3af8c2fc07aa |
| msx.cbsub | cbios_sub.rom | 2fcb40413e7d373f0f2dbdc815ce18746ddf3684 |
| msx.cbmusic | cbios_music.rom | 5c5eb001e6a1fe29edb7abd428a3967bb388e5db |
| msx.cb2logo | cbios_logo_msx2.rom | d4e5b98ce23573669fb44447582d656e390791c0 |
| msx.cbpluslogo | cbios_logo_msx2+.rom | db2635ef7e3f8589518dca65f2e3b515edc5372d |
