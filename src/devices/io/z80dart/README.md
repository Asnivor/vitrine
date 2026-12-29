# Z80 DART

The Zilog Z80 DART (Z8470): two asynchronous serial channels with the Z80 SIO's asynchronous registers and
interrupt structure, for a Z80 daisy chain. First used by the Memotech RS128 (`src/cores/mtx`), whose RS232
board has one at &0C-&0F, after the CTC on the daisy chain, its channels clocked by the CTC's channels 1 and 2.

## Where it comes from

Vitrine's own, written from Zilog's *Z80 DART Product Specification* and the *Z80 SIO/DART User Manual*
(UM0081). No code was taken from other emulators.

## The model

- **Registers:** WR0 (the pointer and the commands: reset external/status interrupts, channel reset, enable the
  interrupt on the next character, reset the transmit interrupt, error reset, return from interrupt), WR1
  (interrupt enables, the receive interrupt mode, status affects vector), WR2 (channel B: the vector), WR3
  (receive enable), WR4 (clock mode, stop bits, parity), WR5 (transmit enable, bits per character). RR0 (receive
  character available, interrupt pending on channel A, transmit buffer empty, DCD, RI, CTS: latched while an
  external/status interrupt is pending), RR1 (all sent, overrun), RR2 (channel B: the vector, modified when the
  status affects it). A channel reset clears the channel's registers but not the vector.
- **Timing:** the machine calls `clock(channel)` for each pulse of the channel's clock; a character goes out after
  (start + data + parity + stop bits) x the clock mode's divisor pulses, to a listener. The transmit buffer and the
  shift register are separate: a second character waits in the buffer.
- **Receiving:** `receive()` puts a character in (an overrun if one is waiting). With `set_receive_fifo` a channel keeps
  three, as the chip does, and the overrun comes with the fourth, which replaces the third. The Kaypro and the QX-10
  have it. The Kaypro 10's CP/M parks the hard disk after a few seconds without a key, and doesn't look at the keyboard
  for 200 ms.
- **Interrupts:** priority A receive, A transmit, A status, then B's; with status affects vector, V3-V1 code the
  source (B transmit 0, status 1, receive 2, special 3; A's 4-7). One source in service at a time, until RETI.
- **As a uPD7201** (`set_upd7201`; the DEC Rainbow has one): the source is in bits 0-2 of the vector for an 8086 or 2-4
  for an 8085, by channel A's WR2, and nothing pending reads 7; RR0's pending bit is as it was when RR2 was read last; and
  RR0 bit 6 is the transmit underrun latch, which a reset sets and `C0h` clears. Digital's self-test looks at all three.
- **An SIO's lines** (the P2000C): with `set_auto_enables` WR3's bit 5 lets CTS hold characters back, which stay in the
  buffer until it is on again; `ready(channel)` is the ready line as a DMA controller's request, by WR1's bits 7 to 5.
- Not modelled: the receiver's own bit timing (a received character arrives whole), parity and framing errors,
  break, the wait line, the synchronous modes (the DART has none).

## Tests (`tests/`)

`z80dart_tests.cpp`: a character's time on the line and the buffer behind it, receiving with an interrupt and
the vector as the status affects it, the transmit interrupt and its reset, the uPD7201's differences, CTS and the ready line, and a state
round-trip.
