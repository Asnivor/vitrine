<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SCSI chain

`ScsiChain`: the targets on one bus, up to eight `ScsiDisk`s by ID and one `ScsiCdrom`, behind one target's interface,
so a controller chip need not know which it has selected. Written for Vitrine. There is one initiator, no arbitration
between targets and no reselection, since none of the targets disconnects.

Tested through `../controllers/wd33c93/tests/wd33c93_tests.cpp`.

Direct tests: `tests/scsi_chain_tests.cpp`, tag `[chain]`.
