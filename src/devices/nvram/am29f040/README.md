<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Am29F040

AMD's Am29F040B: 512K of flash memory in eight 64K sectors. The EasyFlash cartridge carries two, one at ROML and
one at ROMH, and its games save to them (high scores, progress) through EasyAPI.

The family's other sizes (`Am29f040::Chip`, 2026-11-03) share the commands and the model:
- the **Am29F010B**, 128K in eight 16K sectors, device ID 20: Paul Farrow's ZXC3 Interface 2 cartridge;
- the **Am29F032B**, 4M in sixty-four 64K sectors, device ID 41: his ZXC4, and the VIC-20's Vic Flash Plugin;
- Spansion's **S29GL064N** in byte mode, 8M in 128 64K sectors, its unlock cycles at AAA and 555, device ID 7E at
  address 2 (the first of its three ID bytes, as VICE's `flash040core` gives it): the VIC-20's UltiMem. Written from
  Spansion's S29GL-N datasheet's command table.

A whole-chip erase takes a second a sector (8 s on the 040 and the 010, 64 s on the 032). `advance()` runs the chip
on by many cycles at once, for a host that catches it up when it's accessed rather than ticking it.

**Written from:** AMD's Am29F040B datasheet (publication 21445). Vitrine's own code; nothing ported.

## The model

- **Reading** gives the array, except while the chip is busy (a program or an erase), in autoselect, or after a
  failed program: then `read()` gives the status, and `reads_array()` says so, so a host can read the array
  straight while it may.
- **Commands** each follow the unlock cycles, AA to 555 and 55 to 2AA (only A0-A10 decoded):
  - A0: the next write programs that byte. Programming only clears bits; asking for a 1 where a 0 is fails.
  - 90: autoselect. Address 0 gives the manufacturer (01, AMD), 1 the device (A4), 2 a sector's protection (00).
  - 80, then the unlock again and 30 at a sector: erase it. More 30s may follow within 50 µs, each restarting
    that window; any other command drops the erase. 10 at 555 instead erases the whole chip.
  - F0, at any time but while busy: back to reading the array.
- **Erase suspend** (B0, any address, no unlock): a sector erase stops within 20 µs (the datasheet's maximum, the
  only figure it gives), or at once if written in the 50 µs window. The other sectors then read and program as
  ever (autoselect too); a suspended sector reads as status, DQ7 1, DQ6 still and DQ2 toggling. No other erase
  starts, and F0 leaves the erase suspended. 30 (any address) resumes it for the time it had left. A chip
  erase can't be suspended.
- **Status:** DQ7 is the complement of the byte being programmed (0 while erasing); DQ6 toggles on each read;
  DQ5 is set by a failed program; DQ3 is 0 in the sector window and 1 once the erase starts; DQ2 toggles too when
  the address read is in a sector being erased.
- **Times**, the datasheet's typical ones in the host's cycles: 7 µs a byte, a second a sector, 8 s the chip.
  Nothing is instant, since software polls for the end.
- **State:** the command under way and the 8K pages written since the image went in; the rest is the image.

Not emulated: sector protection, and the hardware RESET (the 32-pin chip
has none).

## Tests

`tests/am29f040_tests.cpp`: a byte programmed and polled, a failed program and its reset, autoselect, a
two-sector erase and its timing, a wrong unlock and a dropped erase, a state saved mid-program, and an erase suspended (mid-erase and in its
window), another sector programmed meanwhile, and resumed.
