<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MESH

Apple's "Macintosh Enhanced SCSI Hardware" of the PCI Power Macintoshes and the Bandai Pippin: a controller to which the
program gives one step of the bus at a time (arbitrate, select, send a command, move data, get the status, let go), with a
FIFO of 16 bytes and a transfer counter.

`MeshScsi` is the initiator on the lines of `../../bus_target`. Its DMA side is taken a byte at a time, which is what a
channel of `io/dbdma` does. Its three status outputs, which that channel's commands wait for, are `status()`.

**Ported from** MAME's `src/mame/apple/mesh.cpp` (BSD-3-Clause, R. Belmont and Olivier Galibert).

**Left out:** synchronous transfers (the drives here don't offer them), being selected by another device, and parity faults.

**Tests:** `tests/mesh_tests.cpp`.
