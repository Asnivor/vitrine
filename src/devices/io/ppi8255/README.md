# Intel 8255 PPI

The programmable peripheral interface in mode 0 (three 8-bit ports, port C as two nibbles, bit set and
reset) and, for the Sord M5's FD-5, mode 2 (the bidirectional port A bus: OBF#/ACK#, STB#/IBF and port A's
input latch, used through `ack_output`/`strobe_input` and the port C status pins), a template on its
`Listener` (what hangs off the ports). `asic_quirks` gives the Amstrad Plus
ASIC's imitation of it (ACCC p. 295; Kevin Thacker's asicppi tests). The chip is in `ppi8255.h`.

## Where it comes from

Ported from CPCHawk's `PPI_8255.cs`, the author's own work, so it carries Vitrine's plain GPL
header. Its tests are `src/devices/io/ppi8255/tests/ppi8255_tests.cpp`; CPC-specific coverage remains in
`src/cores/amstradcpc/tests/cpc_ppi_tests.cpp` (from CPCHawk's CpcPpiTests).
