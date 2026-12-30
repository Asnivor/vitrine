<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DBDMA

A channel of Apple's "Descriptor-Based DMA", which the input and output chips of the PCI Power Macintoshes and the Pippin
have about a dozen of. A channel runs a program of 16-byte commands in memory: move data out or in, load or store up to four
bytes, do nothing, stop. Each command can also wait, branch and ask for an interrupt, always or by the channel's status
bits, five of which a device drives by itself.

`DbdmaChannel<Link>` asks the machine for its memory and its devices. A device that takes data at a rate of its own, such as
the sound converter, uses `pull()`.

**Ported from** MAME's `src/mame/apple/dbdma.cpp` (BSD-3-Clause, R. Belmont).

**Different from the chip:** a program that runs 65,536 commands on without a device stopping it kills its channel, where the
real one would go round for ever. Commands take no time.

**Tests:** `tests/dbdma_tests.cpp`.
