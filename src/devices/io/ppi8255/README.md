# Intel 8255 PPI

The programmable peripheral interface in mode 0 (three 8-bit ports, port C as two nibbles, bit set and
reset), a template on its `Listener` (what hangs off the ports). `asic_quirks` gives the Amstrad Plus
ASIC's imitation of it (ACCC p. 295; Kevin Thacker's asicppi tests). The chip is in `ppi8255.h`.

## Where it comes from

Ported from CPCHawk's `PPI_8255.cs`, the user's own work in AIHawk, so it carries Vitrine's plain GPL
header. Its tests are the CPC core's `cpc_ppi_tests.cpp` (from CPCHawk's CpcPpiTests).
