<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# S-DD1

Nintendo's chip in Star Ocean and the Super Nintendo's Street Fighter Alpha 2: it exchanges the upper megabytes of the ROM, and unpacks characters
while the console copies them.

## Where it comes from

ares' `ares/sfc/coprocessor/sdd1` (ISC), commit 620acad1fa. Rewritten; the table of run lengths is calculated.

## The model

- It keeps what the program writes to the console's DMA registers. When a chosen channel reads at its address, unpacking begins there.
- Eight lengths of Golomb codes, 32 contexts, four forms of characters.
- Unpacking takes no time of its own.

Tests: `[sdd1]`, with a stream coded by hand. Star Ocean and Street Fighter Alpha 2 show their pictures.
