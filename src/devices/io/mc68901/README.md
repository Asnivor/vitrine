<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Motorola MC68901

Original implementation using the Motorola register layout. Supply timer clock ticks and
separate TAI and TBI transitions. The interrupt output reflects masks and in-service
priority. Acknowledge returns the vector or -1 for a withdrawn request.

Delay, pulse width and event counting are present. Call `serial_clock` with the input
level once per serial clock, or connect Timer D to both clocks with
`use_timer_d_for_serial(true)` for the ST. Read the transmit pin with `serial_output`.
The USART supports asynchronous frames, synchronous character matching, loopback
and separate transmit and receive buffers. Tests cover Timer D loopback, framing,
parity, overrun and interrupt priorities. External timer pins, synchroniser delays,
break detection and synchronous parity during sync search still need work.
