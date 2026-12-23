<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Progress: the odd machines (branch cl/oddities; this file goes at the end)

DAI, Aamber Pegasus, Applix 1616, Transam Triton, Powertran Cortex, Poly-1, in this order.

- DAI: `src/cores/dai/`, `.dai` tapes, TMS5501 (from cl/usgames, with input 7's interrupt added). Written, not yet built.
- Pegasus: `src/cores/pegasus/`. The CPU draws the picture, as the monitors do. Written, not yet built. No free photograph
  was found on Wikimedia Commons for it, nor for the Applix, Triton, Cortex and Poly-1.
- Applix: `src/cores/applix/`. Written, not yet built. To check: the tape's polarity by a round trip.
- Triton: `src/cores/triton/`, SF.F96364, KR2376. Written, not yet built. No tapes of software were found, only ROMs.
  To check: whether the 4.1 and 5.1 monitors want capitals typed with the shift.
- Cortex: `src/cores/cortex/`, TMS9902, TMS9909, TMS9911, TMS9995 (from cl/smallmix, with the Tutor's debugger header, both
  unchanged). The ROM's source, CDOS and MDEX disks and TI's data manuals came from powertrancortex.com. Written, not yet
  built. To check: the images' side order. Later: the V9938 board for CDOS80 and MDEX80.
- Poly: `src/cores/poly1/` with its server, the Proteus; MC6840, MC6854, FLEX disks. Written, not yet built. Manuals, ROM
  listings and disks from the Poly Preservation Project (GitHub: andrewtrotman). To check: whether the network loads
  POLYSYS, which model goes with which disk. Later: the Proteus's Z80, for CP/M.
- Software: `tests/data/local/oddities/software/`; firmware in `tests/data/local/firmware/<core>/`.
