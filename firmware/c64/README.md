# Commodore 64 firmware

Commodore's own ROMs (KERNAL, BASIC, the character generator, the 1541's DOS) are copyright and are
**not** shipped: the firmware manager finds them where the user puts them (decision 19).

What ships is the fallback the core uses when no original is found: **MEGA65's Open ROMs**, a free
replacement for the KERNAL, BASIC and the character set, written for compatibility from documented
behaviour rather than copied from Commodore's code. Like all firmware here, these files are not part
of Vitrine's program code: they are data files shipped alongside it, resolved by the firmware manager
and never compiled in. A packager who cannot ship them can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `open-roms/kernal_generic.rom` | Open ROMs KERNAL (generic C64 build) | 8192 | `2ecf1bf1553bf77ba8a007a18a1a7c291d215b33` |
| `open-roms/basic_generic.rom` | Open ROMs BASIC (generic C64 build) | 8192 | `4468852d4fde3394ca750f45d1c83914e218dac5` |
| `open-roms/chargen_openroms.rom` | Open ROMs character set | 4096 | `466e399a5e994b52f6cef6019b32b9f6b504cd14` |

**Where from:** github.com/MEGA65/open-roms, the `bin/` folder at commit
`f9a1bab1fddc99aeb872ca7c15dac71197c86ac7` (2021-08-24, the last build of the binaries). The generic
KERNAL and BASIC must be used together, as their README says; the character set is interchangeable.

**Licence:** GNU Lesser General Public License 3.0 or later (© Paul Gardner-Stephen 2019, Roman
Standzikowski 2019-2021), with some BASIC files under the MIT licence (© Microsoft Corporation, from
its open-sourced 6502 BASIC). `open-roms/LICENSE`, `COPYING`, `COPYING.LESSER` and `CREDITS.md` are the
project's own files, kept beside the ROMs.

**Compatibility:** the Open ROMs aim at compatibility, not identity. Software that jumps into the
middle of Commodore's KERNAL or BASIC won't run on them, and accuracy work (test suites, comparing
with real hardware) needs the originals. The core says which set it is running.
