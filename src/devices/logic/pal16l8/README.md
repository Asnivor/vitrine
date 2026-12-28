# PAL16L8

A programmable array logic part, as a machine programs it: a PAL is its fuse map, so the machine names
the program. One so far: the CPC 6128's memory-mapping latch (the RAM configuration and, with a
standard memory expansion, the 64K bank). The part is in `pal16l8.h`.

## Where it comes from

Ported from CPCHawk's `PAL16L8.cs`, the author's own work, so it carries Vitrine's plain GPL
header. The RAM configurations follow CPCWiki ("Gate Array", RAM configuration; "Standard Memory
Expansions"). Tested through the CPC core (`src/cores/amstradcpc/tests/cpc_media_tests.cpp`,
`src/cores/amstradcpc/tests/cpc_boot_tests.cpp`).

Tests: `src/devices/logic/pal16l8/tests/pal16l8_tests.cpp`.
