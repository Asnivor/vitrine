<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Spectrum

**Status: built** (Vitrine's first core). This page is the map; each topic has its own document. The source and
what was ported from where are in [`src/cores/zxspectrum/README.md`](../src/cores/zxspectrum/README.md).

## The core

A port of ZXHawk, BizHawk's Spectrum core, onto Vitrine's shared devices: the Z80 (Vitrine's rewrite of BizHawk's
`Z80AOpt`), the AY, the beeper, the tape and the disk controllers. ZXHawk's control names, SyncSettings values and
class structure are kept, so movies' input logs and fixes carry across. Where ZXHawk and the hardware (or Fuse)
disagree, Vitrine follows the hardware; movies need not sync with AIHawk's.

**Models** (`machine`): the 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion ZS-256 (decision 13),
Timex's TC2048, TC2068 and TS2068 ([below](#the-timex-machines)), and the TK90X, TK95, Inves Spectrum+ and Didaktik
Gama ([below](#the-48k-clones)).
The Amstrad ROMs ship in `firmware/zxspectrum/`; the Pentagon, Scorpion, Timex, clones' and TR-DOS ROMs come
from the user.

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

## The 48K clones

`machine/clones.*`, `machine/ula.*`. The timings and the Inves's bugs follow ZEsarUX, whose author measured them on real
machines; the ports of the Gama's 8255 are Didaktik's.

| `machine` | Machine | Frame | Contention, floating bus | Its own |
|---|---|---|---|---|
| `MicrodigitalTK90X` | Microdigital TK90X (Brazil, 1985) | 228 T by 262 lines at 60 Hz (59,736 T), or by 312 at 50 Hz (71,136 T): `tk_television` | as the 48K, from 95 T into line 38 or 64 | UDG and TRACE; messages in Portuguese or Spanish, chosen as it starts |
| `MicrodigitalTK95` | Microdigital TK95 (Brazil, 1986) | as the TK90X | as the TK90X | a full-travel keyboard and a revised ROM |
| `InvesSpectrumPlus` | Investronica Inves Spectrum+ (Spain, 1986) | 228 T by 312 lines (71,136 T) | none; the bus reads &FF | below |
| `DidaktikGama` | Didaktik Gama (Czechoslovakia, 1987) | as the 48K: it has Sinclair's own ULA | as the 48K | a second 32K and an 8255 |

- **Clocks.** The TKs' is the published 3.58 MHz, taken as 3.579545 MHz. No source gives the Inves's: 3.5469 MHz is
  inferred from its frame length and a 49.86 Hz picture.
- **The joystick.** The TK90X's and TK95's socket is a Sinclair one (6 to 0). The Inves and the Gama take a Kempston; the
  Gama's plugs into its 8255.
- **The Inves's gate array**:
  - Its interrupt comes where the picture begins, not in the blanking above it. A frame here starts at the interrupt, so
    the border over the picture is the one drawn after it. Effects timed from HALT for a Spectrum appear elsewhere.
  - An OUT to the ULA also reads the RAM at the port's address, and the two bytes AND. For ports below &4000 that is the
    16K of RAM under the ROM, which can be written and never read: `POKE 254,0` silences a game's sound and border.
  - The border shows the byte as written for a T-state before the masked one.
  - The speaker follows MIC exclusive-or EAR.
  - Accepting an interrupt writes &FF at the address in I and R, so a game with its IM 2 table in RAM may lose a byte.
  - RAM starts as &FF and &00 by turns.
  - The change of colour delay with BRIGHT is not modelled.
- **The Gama's 8255**: port &1F is port A (the joystick), &3F port B, &5F port C and &7F the control register. C0 chooses
  the 32K at &8000: `OUT 127,128` then `OUT 95,1` brings in the second, `OUT 95,0` the first. The printer on its other pins
  isn't modelled, nor are the 8255's modes 1 and 2. The Didaktik 40/80 disk interface fits it; the Fuller Box doesn't,
  as its ports clash. A snapshot of a Gama holds the 48K paged in.
- **Not offered**: the Didaktik M, whose own ULA's frame timing no source gives.

## The Timex machines

| `machine` | Machine | Frame | ROM | Extras |
|---|---|---|---|---|
| `TimexTC2048` | Timex Computer 2048 (Portugal) | 69,888 T-states of 3.5 MHz, 50.08 Hz | 16K, the 48K's with seven bytes changed | Kempston port built in |
| `TimexTC2068` | Timex Computer 2068 (Portugal) | as the TC2048 | 16K HOME and 8K EXROM | cartridge connector, AY-3-8912, two joystick ports |
| `TimexTS2068` | Timex Sinclair 2068 (USA) | 58,688 T-states of 3.528 MHz (14.112 MHz / 4): 224 by 262 lines, 60.11 Hz | the same two | as the TC2068 |

**The ROMs.** A TC2068 has the TS2068's HOME ROM and EXROM unchanged: Fuse's sets for the two machines are the same
bytes, and both start with Timex Computer Corp.'s copyright line. The Polish Unipolbrit 2086 is a TC2068 whose HOME ROM differs
in 52 bytes; it is accepted in the HOME ROM's place (`zx.romts2068home`). None of them may be distributed.

**The SCLD** takes the ULA's place (`machine/timex.*`, `machine/ula.*`):

- **Port &FF** (read and write): bits 0-2 the picture, 3-5 the ink of the 512-pixel mode (its paper and the border are
  the complement, all bright), 6 holds the frame interrupt off, 7 picks the bank the next port switches in.
- **Port &F4**: a bit for each 8K of the address space, 0 for the machine's own (HOME) memory and 1 for the DOCK (the
  cartridge) or the EXROM.
- **Pictures**: 0 the Spectrum's; 1 the second one at &6000; 2 the 8 by 1 colour mode, with an attribute at &6000 for
  each bitmap byte; 6 the 512 by 192 one, with alternate columns from the two files. The picture is always drawn two
  pixels to a Spectrum pixel, so a program may change mode in mid-frame. The TS2068's pixels are 0.87 as wide as they
  are high on an NTSC set.
- **Timing**: contention is the 48K's pattern over &4000-&7FFF, whichever bank is there. The first pixel comes at
  T-state 14,321 on the PAL machines and 9,169 on the TS2068 (Fuse's figures). There is no floating bus.

**The 2068s' AY** is at &F5 (register) and &F6 (data). Reading its port A with A8 or A9 high gives the left or right
joystick, active low: the "Timex 2068, left port" and "right port" joystick types.

**Cartridges** (`.dck`, the "Timex Command Cartridge" slot): the DOCK bank and any chunks of the EXROM and HOME banks
the image replaces, RAM included. Putting one in switches the machine off and on. `[zx][timex]` starts Gyruss, Hungry
Horace, Androids, Crazy Bugs!, Penetrator and Shadow of the Unicorn (machine-code, BASIC and 64K cartridges).

**Tapes** load at their own speed through the EXROM's loader, which flash loading traps at &0111. `.z80`, `.sna` and
`.szx` snapshots keep the machine and its two registers.

**Not there**: the Timex FDD 3 and 3000 disk systems, the TS2040 printer beyond what the ZX Printer option covers, and
the bus expansion unit. ULAplus, TurboSound and the Spectrum's disk interfaces are not offered on these machines. The
contention figures are Fuse's and have not been checked against hardware here.

Sources: the TS2068 Technical Manual, Fuse (GPL-2.0-or-later) and libspectrum's timings.

## Open items

The core's unfinished work is listed with every other core's in [open-items.md](open-items.md).
