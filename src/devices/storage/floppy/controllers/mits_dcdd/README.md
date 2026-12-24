# MITS 88-DCDD

The Altair 8800's disk controller with its Pertec 8-inch drives: 77 tracks of 32 hard sectors. The computer does all the
work, a byte every 32 microseconds.

- `MitsDcdd` has the three registers (status and drive choice, sector and control, data) and up to four drives, each
  with a `HardSectorDisk`. It has nothing to run: every answer is worked out from the time of the question.
- The status bits are low when true. A drive with no disk in it can't be chosen.
- Stepping takes 10 ms and 20 ms to settle, loading the head 40 ms.
- Writing starts 280 microseconds after the hole and goes off at the next one.
- Not there: the interrupt at each sector, which the controller can be told to make and no software here uses.

Written for Vitrine from MITS' 88-DCDD manual's description of the registers and what the disk boot loader ROMs wait for
(disassembled). The delays from the hole are the manual's nominal ones. Nothing was measured.

Tests: `tests/mits_dcdd_tests.cpp`, tag `[mits_dcdd]`.
