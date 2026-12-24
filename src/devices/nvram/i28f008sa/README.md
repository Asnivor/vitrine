<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# i28F008SA

Intel's 28F008SA FlashFile memory: 1M in sixteen 64K blocks, the chip on the Cambridge Z88's flash cards.

**Written from:** Intel's 28F008SA datasheet (order number 290429). Vitrine's own code; nothing ported.

## The model

- **Commands** are single bytes written anywhere: `FF` read the array, `90` the identifier (89, A2), `70` the status,
  `50` clear the status's errors, `40` or `10` program (the next write is the address and the byte), `20` then `D0`
  erase the block written to, `B0` suspend an erase and `D0` resume it.
- **Status:** bit 7 ready, 6 erase suspended, 5 erase failed, 4 program failed, 3 Vpp was low. Errors stay until `50`.
  Bits 5 and 4 together: the erase's second byte wasn't `D0`.
- **Programming** only clears bits; asking for a 1 where a 0 is fails. It and erasing need `set_vpp(true)`.
- **Times**, typical ones in the host's cycles: 8 µs a byte, 1.6 s a block.

## Not modelled

The RP# (deep power-down) and RY/BY# pins, which the Z88's cards tie high and leave open.
