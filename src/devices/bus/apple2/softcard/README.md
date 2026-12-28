<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Microsoft SoftCard

A Z80 card (1980) for the Apple II's slots, which made the Apple the most common CP/M machine of its day. It has no ROM and
no memory: its Z80 uses the Apple's.

## How it works

- **Whose turn it is.** After a reset the 6502 runs. A write to any address of the card's page, $Cn00 to $CnFF, stops the
  6502 and lets the Z80 go on from where it was (from 0 after a reset). The Z80 writes to the same page, which it sees at
  $En00, to hand the bus back. CP/M does this for every disk sector, key and character, which are the 6502's work.
- **Addresses.** The card's switches put the Z80's addresses elsewhere in the Apple's, so that CP/M finds RAM from 0 up:

  | Z80 | Apple | |
  |---|---|---|
  | $0000-$AFFF | $1000-$BFFF | main memory |
  | $B000-$DFFF | $D000-$FFFF | the language card's memory |
  | $E000-$EFFF | $C000-$CFFF | ports and slots |
  | $F000-$FFFF | $0000-$0FFF | the 6502's zero page, stack, text screen |

- **Speed.** 2.04 MHz: two of the Z80's states in each of the Apple's cycles.

## Origin

Our own code, on Vitrine's Z80. The addresses are from the *SoftCard* manual's memory table (Microsoft, 1980), and MAME's
`a2softcard.cpp` (BSD-3-Clause) has the same.

## Not modelled

The 6502's refresh cycles while the Z80 runs, the switch that turns the shuffled addresses off, and interrupts for the Z80.

## Tests

`tests/softcard_tests.cpp`: the addresses, the hand-over both ways, the speed and states. The Apple II's tests start CP/M.
