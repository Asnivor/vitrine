# MEGA65 firmware

The MEGA65's own ROM (BASIC 65, the versions numbered 920xxx) is licensed to owners of the machine and is
**not** shipped: the firmware manager finds it where the user puts it.

What ships is **MEGA65's Open ROMs** in their build for the MEGA65: a free KERNAL and BASIC, written for
compatibility from documented behaviour rather than copied from Commodore's code. Like all firmware here,
the file is not part of Vitrine's program code: it is a data file shipped alongside it, resolved by the
firmware manager and never compiled in. A packager who cannot ship it can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `open-roms/mega65_orfont.rom` | Open ROMs for the MEGA65, with the Open ROMs' own character set | 131072 | `0be99b0a499b52856c67caa8b6ad0f189edcfee3` |

**Where from:** github.com/MEGA65/open-roms, the `bin/` folder at commit
`f9a1bab1fddc99aeb872ca7c15dac71197c86ac7` (2021-08-24, the last build of the binaries).

**Not shipped:** the same folder's `mega65.rom` (SHA-1 `bbdfca752a6e7b81fbbf70c5555444d82fad8af7`), which
differs only in its two character sets: it carries Retrofan's PXLfont, for which no licence file was found.
The core takes it as well, if the user has it.

**Licence:** GNU Lesser General Public License 3.0 or later (© Paul Gardner-Stephen 2019, Roman
Standzikowski 2019-2021), with some BASIC files under the MIT licence (© Microsoft Corporation, from
its open-sourced 6502 BASIC). `open-roms/LICENSE`, `COPYING`, `COPYING.LESSER` and `CREDITS.md` are the
project's own files, kept beside the ROM.

**What it can't do:** its BASIC is the C64's with additions, not BASIC 65, and its memory map in the
machine's own mode is not the C65's. By its own notes it has no DOS for the built-in drive or the SD card:
programs load from a drive on the serial bus. Programs written for the MEGA65's own ROM don't run on it.
