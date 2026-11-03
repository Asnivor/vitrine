<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Paul Farrow's ZXC cartridges

Paul Farrow's ZXC2, ZXC3 and ZXC4 are Interface 2 cartridge boards that page 16K banks of a larger ROM. His game
conversions, compilations, ZX80 and ZX81 emulators, test programs and shadow ROMs (fruitcake.plus.com) are built on
them. Built 2026-11-03, from his descriptions of each board's paging control; the code is Vitrine's own
(`src/cores/zxspectrum/hardware/zxc_cartridge.*`).

## Using it

- **Setting:** the sync setting "Interface 2 cartridge board": Sinclair (the default: an 8K or 16K ROM), ZXC2,
  ZXC3 or ZXC4. A cartridge put in the "Interface 2 cartridge" slot is then built on that board. Like the slot, it's
  on the 16K, 48K, 128 and +2.
- **Images:** the cartridge's ROM from bank 0.
  - **ZXC2:** an EPROM of up to 256K. A smaller one repeats to fill the 16 banks, as its unconnected address lines
    leave it.
  - **ZXC3:** up to 128K, in a 29F010 flash.
  - **ZXC4:** up to 4M, in a 29F032B flash.
  - On the ZXC3 and ZXC4, the flash past the image is erased.
- **The machine's ROM stays in:** when the cartridge pages itself out, the machine's ROM shows, or an Interface 1's
  when that is paged in. The interfaces that page over a ROM page over the cartridge too.
- **Flash writes** (a ZXC3 or ZXC4 program reprogramming its flash) are kept in savestates and movies, but not
  written back to the image file.

## The paging control

The Interface 2's connector carries no M1, so the board decodes the address of **every** memory access to the ROM
area: a read, an opcode fetch or a write. An access to its control area sets its latch from the address's low bits.
The change takes effect after the access that made it, as the latch's does at the end of the cycle.

| Board | Control area | Bits |
|---|---|---|
| ZXC2 | &3FC0-&3FFF | A0-A3 bank (16), A4 page out, A5 lock |
| ZXC3 | &3FC0-&3FFF | A0-A2 bank (8), A3 the flash's /WE, A4 page out, A5 lock |
| ZXC4, at power on | &3FC0-&3FFF | as the ZXC3, within the bank set |
| ZXC4, moved down | &0000-&1FFF | A0-A5 as above, A6-A10 bank set (32 of 8 banks), A11 cassette traps, A12 Interface 1 traps |

- **Lock** holds the latch until a reset. **A reset** clears it: bank 0 paged in, unlocked, the ZXC4's bank set 0 with
  its control area at the top.
- **The flash's /WE:** with A3 set, a write to the cartridge (outside the control area) reaches the flash. Programs
  drive its AMD commands, whose unlock cycles at 5555 and 2AAA (or 555 and 2AA) are banks 1 and 0. The ZXC3 can't
  program its top 64 bytes; the ZXC4 can, with its control area moved down.
- **Moving the ZXC4's control area:** an access with A3 and A4 set and A5 clear (as &3FD8) moves it down. One with A3
  and A5 set and A4 clear (as &0028) moves it back. Neither changes anything else.
- **The ZXC4's traps** act whatever the lock. Each lays its bank, of the current bank set, over the latch's without
  changing the latch. While one trap's bank is in, the other's addresses don't override it.
  - Interface 1: an access to &0008 (the error restart) or &1708 (CLOSE #) pages in bank 2. Once it is in, one to
    &0700 returns.
  - Cassette: an access to &04C2 (SA-BYTES) or &0556 (LD-BYTES) pages in bank 3. Once it is in, an access to &04C2,
    &0556 or &0555 returns.
  - **Returning** brings back the latch as it was: its bank, paging and lock. A shadow ROM's start-up code leaves the
    latch paged out and locked, so the return is to the machine's ROM.
  - **While a trap's bank is in**, the cartridge stays paged in and the lock gives way. A control access changes the
    latch, but the trap's bank stays on top while its traps are enabled. To reach another bank, the shadow ROM switches
    its traps off from the lower area, and the latch's bank shows. To return, it switches them on again, with the
    latch paged out and locked.
  - Paul Farrow's unit test settles these points, which his description leaves open.

**Not modelled:**
- The Z80's refresh cycles, which reach the control area too: with I = &3F and R's bit 7 set. The documentation
  advises keeping I in &80-&BF.
- The boards' other configurations: the standard ROM, and the ZXC2's switch-selected banks.
- The ZXC3's and ZXC4's disable jumper.

## Tests

`src/cores/zxspectrum/tests/zxc_tests.cpp`:
- **The ZXC2:** banks, a smaller EPROM's mirror, page out, lock, reset.
- **The ZXC3:** its flash's IDs read, a byte programmed and a sector erased through the latch's /WE.
- **The ZXC4:** its control area moved down and back, bank sets, and both kinds of trap.
- **On a 48K:** a cartridge that pages itself out runs the 48K ROM into BASIC.
- **Paul Farrow's unit tests** for the ZXC3 and ZXC4 (local, `tests/data/local/zx/if2/zxc`). Each erases its flash,
  programs, reads back and pages every bank (the ZXC4's adds the lower area, bank sets and 20 trap checks), and lists
  each check with a tick or a cross.
  - The first failure stops it, and a pass ends with "PRESS RESET TO UNLOCK ...".
  - The test checks that every mark is a tick and that the list ends in that prompt.
  - Both pass: the ZXC3's in 3000 frames, the ZXC4's in 6000 (its whole-chip erase alone takes 64 s).

His ZXC4 shadow ROM files (the Interface 1 and RS232 ones) look like Cartridge Creator pieces rather than flash images.
Their start-up code picks bank set 1 and its trap banks 2 and 3, while each file holds two banks: the start-up code,
then the trap's code. So they aren't tested as they are; the traps are tested with images made for the purpose.
