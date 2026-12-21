<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Serial (RS232) printer

A printer on an RS232 port: the receiving half of a UART that takes the bytes a machine bit-bangs on its TXD line.
It does not draw a page; the bytes go to a file through the host's `emu::Printer` service. The ZX Spectrum 128 and +2
use it (the sync setting "Printer"; their ROM sends LPRINT, LLIST and COPY to the RS232 port), and the +2A and +3 have
it beside their Centronics port.

**Written from:** the asynchronous serial frame (a start bit of space, eight data bits least significant first, one or
more stop bits of mark), and the 128 ROM's own sender (ROM 0 &08AB: wait for DTR, then TXD on the AY's port A bit 3,
two stop bits, the bit time from BAUD, 9600 by default). Vitrine's own code.

## What it does

- **`line(time, mark)`** is called when the machine writes its TXD line, with the time in the machine's clock.
  Nothing runs between writes: the samples due before a write are taken then, from the level the line has held.
- **A falling edge while idle** starts a frame. Each bit is sampled in its middle (1.5, 2.5 … bit times after the
  edge), so a sender a few percent off the rate still arrives; the ninth sample is the stop bit.
- **A stop bit of space** is a framing error: the byte is dropped, as a receiver would.
- **`advance(time)`** takes the samples due up to the frame's end, so a byte finished late in a frame is not held.
- `printed()` is output only, cleared by the machine as a frame starts, and never part of the state; the receiver's
  state (the line, a frame in progress, its start, the bit count, the shift register) is.

## Not done

- No page: the printer's control codes and character set are not rendered.
- The rate is fixed when it is made (9600 baud, the 128's default): a program that changes BAUD (`FORMAT LINE`) is
  received at the wrong rate. Hardware handshaking beyond DTR held ready is not modelled.

## Tests

`tests/serial_printer_tests.cpp`: "Hello", CR, LF, 0x00 and 0xFF at the rate and 4% either side of it; a frame with a
space stop bit dropped; the state round-trips mid-byte. The ZX core's test (`src/cores/zxspectrum/tests/centronics_tests.cpp`)
prints `LPRINT "hi"` from 128 BASIC on the 128 and +2 through the ROM's own routine.
