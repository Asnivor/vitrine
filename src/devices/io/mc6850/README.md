# MC6850

The Motorola MC6850 ACIA (asynchronous communications interface adapter): the BBC Micro's cassette
and RS423 port, behind the Serial ULA, and the Atari ST's keyboard and MIDI ports.

## Origin

beebjit by Chris Evans (github.com/scarybeasts/beebjit), `mc6850.c`, GPL-3.0. Its details are
measured on BBCs:
- **DCD:** its rising edge is latched (and can interrupt); a read of the data register unlatches it.
- **CTS:** high inhibits TDRE.
- **Overrun** shows only once the byte before it has been read.
- **A master reset** clears the control register as well (the datasheet says it doesn't; the Frak
  tape needs it to).
- **At the /64 divider** the receiver takes one look in four: 300 baud read from a tape decoded at
  1200 baud's bit rate, or a line looked at four times in each of its bits by a sender with a clock of its own.
  The four are counted from each start bit (which must last for two looks), as the data sheet has it; beebjit
  counts them from the last reset, which can put the looks on a bit's edges.

## Use

- **Registers:** `read`/`write` with A0 (0: control or status, 1: data).
- **Receive:** `receive_bit()` for each bit cell from the line.
- **Lines:** `set_dcd`, `set_cts`; `irq()` is the interrupt.
- **Transmit:** whatever is attached takes a written byte with `transmit()`. The BBC's tape has
  nothing to record it.
