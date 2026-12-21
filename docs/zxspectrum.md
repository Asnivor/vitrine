<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Spectrum

**Status: built** (Vitrine's first core). This page is the map; each topic has its own document. The source and
what was ported from where are in [`src/cores/zxspectrum/README.md`](../src/cores/zxspectrum/README.md).

## The core

A port of ZXHawk, BizHawk's Spectrum core, onto Vitrine's shared devices: the Z80 (Vitrine's rewrite of BizHawk's
`Z80AOpt`), the AY, the beeper, the tape and the disk controllers. ZXHawk's control names, SyncSettings values and
class structure are kept, so movies' input logs and fixes carry across. Where ZXHawk and the hardware (or Fuse)
disagree, Vitrine follows the hardware; movies need not sync with AIHawk's.

**Models** (`machine`): the 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion ZS-256 (decision 13).
The Amstrad ROMs ship in `firmware/zxspectrum/`; the Pentagon, Scorpion and TR-DOS ROMs come from the user.

## Topics

| Topic | Where |
|---|---|
| The ULA's timing, contention, the floating bus, Issue 2/3 EAR behaviour, from Ferranti's own drawings | [ferranti-ula.md](ferranti-ula.md) |
| ULAplus (the 64-colour palette) | [ulaplus.md](ulaplus.md) |
| Tape loading: accelerated loaders (on by default) and flash loading (off) | decision 11 in [README.md](README.md) |
| The tape and disk panels; turning a tape or a snapshot into a +3 disk | [tape-disk-panels-and-tape-to-disk.md](tape-disk-panels-and-tape-to-disk.md) |
| The +3's uPD765 against Kevin Thacker's suites | [fdc-suites.md](fdc-suites.md) |
| Disk interfaces: MGT +D and DISCiPLE, Opus Discovery, Didaktik 40/80, Beta 128 | [plusd.md](plusd.md), [opus.md](opus.md), [didaktik80.md](didaktik80.md), [beta128.md](beta128.md) |
| Interface 1 and Microdrives | [interface1.md](interface1.md) |
| Multiface One, 128 and 3 | [multiface.md](multiface.md) |
| ZX Printer | [zx-printer.md](zx-printer.md) |
| Currah MicroSpeech | [currah-microspeech.md](currah-microspeech.md) |
| ZXC2/ZXC3/ZXC4 banked Interface 2 cartridges | [zxc-cartridges.md](zxc-cartridges.md) |
| RZX input recordings | [rzx.md](rzx.md) |
| AY music in the jukebox, and ripping a game's music to `.ay` | [jukebox.md](jukebox.md) |
| Snapshots: `.sna`, `.z80` and `.szx` in and out | the core's README |

## Open items

The core's unfinished work is listed with every other core's in [open-items.md](open-items.md).
