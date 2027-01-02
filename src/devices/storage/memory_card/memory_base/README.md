<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Memory Base 128

NEC's box with 128K and batteries for saved games, which Koei sold as the Save-kun. It goes between a PC Engine and its controller. The PC Engine core
uses it.

The console has two lines to the controller, SEL and CLR, and reads four back. The box takes a bit of SEL each time CLR rises, lowest bits first:

| Bits | What |
|---|---|
| 8 | The call, A8. From here on the box answers and not the controller. |
| 2 | Any bit, then 1: it gives that one back on the third line, so the console knows that it is there |
| 1 | 1 reads, 0 writes |
| 10 | Where, in units of 128 bytes |
| 3 and 17 | How much: bits beyond whole bytes, and bytes |
| as many | The data. What is read comes on the first line. |
| 3, or 5 after writing | Anything. Then the controller answers again. |

What the saves look like in the memory is the games' own business: a directory in the first 1K, which the first game that uses the box makes.

Derived from David Shadoff's `PCE_Save128` (MIT), a copy of the box for a programmable chip.
