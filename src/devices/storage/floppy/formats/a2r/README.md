<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A2R

Applesauce's flux images (`.a2r`), versions 2 and 3: every reading that was made of every track, as the times between
the reversals. `parse_a2r` lists the captures; what they become is the machine's format's business (`formats/mac` makes
a 3.5" disk of them).

| Chunk | Read |
|---|---|
| `INFO` | the drive's number, and whether the disk was write-protected |
| `STRM` (version 2) | captures, in ticks of 125 ns |
| `RWCP` (version 3) | captures, in ticks of the chunk's own length |
| `SLVD` (version 3) | solved tracks: one revolution each |
| others | passed over |

Written from John K. Morris's published reference (applesaucefdc.com). Read only.

## Tests

`tests/a2r_tests.cpp`, tag `[a2r]`: both versions built by hand, damaged ones refused. What a disk becomes is tested in
`formats/mac/tests`.
