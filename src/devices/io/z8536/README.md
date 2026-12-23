# Zilog Z8536 CIO

The counter/timer and parallel I/O unit: three ports, three 16-bit counters, and 49 registers behind a control port that
takes a register's number and then its value. The GDR made it as the U82536, which is where it is used here: the KC
compact (`cores/amstradcpc`) counts its interrupts and drives its printer with one.

Header only (`z8536.h`). The machine passes the levels of the pins in with `set_pins()`, and the counters with an external
count input count their edges there; `tick()` is needed only while `clocked_counters()` says that one counts the clock.

**Not modelled:** the handshake modes, pattern matching, linked counters, and the interrupt acknowledge cycle's vector.
The registers for them can be written and read back, and do nothing.

## Where it comes from

Written for Vitrine from Zilog's data sheet, "Z8536 CIO Counter/Timer and Parallel I/O Unit". One thing it does not state
outright is when a trigger's reload happens. Here it is on the next edge that clocks the counter, as the sheet has the
reload after a count of 1. The KC compact's handbook puts its frame interrupt at the second end of HSYNC in a VSYNC, and
only that reading gives it.

Its tests are in `tests/`; the KC compact's (`cores/amstradcpc/tests/cpc_kc_compact_tests.cpp`) run it under the firmware.
