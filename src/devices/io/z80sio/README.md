<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Z80 SIO (synchronous modes)

Zilog's Z80 SIO: two serial channels whose synchronous modes shift characters bit by bit on the channel's receive
and transmit clocks. The asynchronous modes are the Z80 DART's, in [`../z80dart`](../z80dart); this component holds
what a synchronous link needs, for the Quick Disk interfaces (Sharp's MZ-1E14 and MZ-800/1500, Radofin's Aquarius
Quick Disk).

## Written from

- Zilog's *Z80 SIO/DART user manual* (UM0081), "Synchronous Modes": the register bits, the hunt phase, sync
  character load inhibit, the CRC generator and checker and their 8-bit receive delay, the transmitter's behaviour on
  an underrun.
- Checked against the two ROMs that drive it: Bernd Krueger-Knauber's commented disassembly of the MZ-1E14's ROM
  (Ideal Line, `tools/newcores/ref/mz/docs/idealine/mz-1e14asm/`), and AQ-DOS (`qd1_02.bin`, descrambled).

No code was ported.

## The model

- `receive_bit()` and `transmit_bit()` are the channel's receive and transmit clocks; characters go least significant
  bit first.
- Monosync matches WR7 and sends WR6; bisync matches and sends WR6 then WR7; external sync skips the hunt.
- RR0's Sync/Hunt bit is set while hunting. With WR3's sync character load inhibit set, characters equal to WR7 are
  dropped.
- The receive CRC checker runs a character behind the buffer: a character goes through it when the next one arrives.
  That lets software read a mark character and then enable or reset the checker with the mark still counted, and
  means a block's CRC is checked once one more character has followed its two CRC bytes. Both Quick Disk ROMs read
  three characters after a block's data for that reason.
- On an underrun, the transmitter sends its CRC if WR0's "reset Tx underrun/EOM latch" was given and WR5's Tx CRC
  enable is set, then sync characters; otherwise sync characters straight away. RR0 bit 6 shows the latch.
- The receive interrupts (the first character or every one, WR1) and the transmit buffer's, with channel B's vector and
  its status bits, and the daisy chain: `interrupt_request`, `ieo`, `acknowledge`, `reti`. The Luxor ABC 800's cassette
  uses them.
- DTR and RTS (WR5) are outputs the machine reads; DCD and CTS are inputs it sets.

## Not built

The external/status interrupts and their latched bits, the asynchronous modes (use the DART), SDLC, parity and character lengths other than 8 bits in the synchronous modes, and the x16/x32/x64 clock
modes. The Quick Disk interfaces and the ABC 800's cassette use x1 clocks and 8-bit characters.

## Tests

`tests/z80sio_tests.cpp` (`[z80sio]`): a transmitter-to-receiver bisync loopback with the CRC checked as the MZ's ROM
checks it; a corrupted block reading with a CRC error; the modem lines; the receive interrupts and
their vectors.
