<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hughes HLCD 0488

The driver of a liquid crystal display of sixteen rows by sixteen columns, as in the Microvision. It takes its picture a row or so at
a time from the processor, four bits at once, and only drives the glass: what the eye sees of rows that take turns is the
machine's business.

`hlcd0488.h`: derived from MAME's `src/devices/video/hlcd0488.cpp` (BSD-3-Clause, Wilbert Pol and hap; see
`THIRD-PARTY-NOTICES.md`). The opposite polarity isn't there, which the Microvision doesn't use.

Tests: `tests/hlcd0488_tests.cpp` (`[hlcd0488]`).
