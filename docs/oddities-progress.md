<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Progress: the odd machines (branch cl/oddities; this file goes at the end)

DAI, Aamber Pegasus, Applix 1616, Transam Triton, Powertran Cortex, Poly-1, in this order.

All six build. State on 2026-12-24:

- DAI, Pegasus, Applix, Triton, Cortex: tried by hand with software from every medium there is, documents written
  (`docs/<core>.md`), loading commands for the DAI and the Cortex. The tests of 0e4fe2c and later haven't run yet.
- To check with the next build: the Applix writes its disk, the Triton reads its own tape, `BOOT` and `LOAD` by the shelf.
- Poly: the server's disk bus was inverted once too often, so it never booted. To check with the next build: POLYSYS over
  the network, which model goes with which disk, BASIC, graphics, sound, `polydev` with `polysys5.dsk`. Then
  `docs/poly1.md` (named in the index already).
- No free photograph was found for any but the DAI.
- At the end: `debug` and `suite` builds, and this file goes.
