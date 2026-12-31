<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PlayStation Geometry Transformation Engine

The PlayStation CPU's second coprocessor. Original implementation from
psx-spx, Geometry Transformation Engine. All arithmetic is integer. The
normalised reciprocal approximation uses a compile-time seed table.
The command interface returns latency to the R3000 in processor clocks.

The [gte] cases exercise projection, flags and colour. The core's local
capture test feeds all 64 registers from gte-fuzz, executes each recorded
command and checks readback. All 1150 captured cases match.
Of the undocumented opcodes, 00h does the same as RTPS (01h) and 1Ah the same as DCPL (29h). All others clear the
flags and take one clock, by Mednafen's source. Partial results during execution are open.
