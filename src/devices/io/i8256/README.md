# Intel 8256AH MUART

A serial port, two parallel ports, five timers and an interrupt controller in one chip.

- **Origin:** our own, from Intel's data sheet and application note AP-153.
- **Here:** the eight interrupt levels with and without nesting, the timers with their counting pins and in pairs, port 1 with
  its edge interrupt, port 2, and the serial port with a character's real length.
- **Not here:** port 2's handshake, timer 5's trigger from a pin, breaks, parity and framing errors, and serial rates taken
  from a pin (nothing is sent then).
- **Used by:** the Philips :YES.
