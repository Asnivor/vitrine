<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CopyQM

`.cqm`: the files of Sydex's CopyQM, a program that made many copies of a disk. A header of 133 bytes that starts
`CQ`, a comment, and the sectors of all tracks, in which runs of one byte are shortened. Every track has the same shape.

Our own reader, written from the header's published fields and checked with the Bondwell 14's disks. Nothing writes it.
Tests: `[copyqm]` in `../../tests/copyqm_tests.cpp`.
