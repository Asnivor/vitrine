<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple disk images

DOS-order .do and .dsk and ProDOS-order .po images produce circular 6-and-2 GCR
streams. The writer emits 4-and-4 addresses, 10-bit sync words, address and data
prologues, epilogues and running XOR checksums. An export requires all sixteen
valid sectors of each dirty track. NIB tracks preserve the input eight-bit cells.
WOZ 1 and 2 retain their quarter-track map and track lengths. WOZ 2 applies the
INFO chunk's cell timing. Exports write changed tracks at their original byte
offsets and update the CRC. Flux-timing chunks require a separate decoder.

Vitrine code based on *Beneath Apple DOS* and the
[WOZ disk image reference](https://applesaucefdc.com/woz/reference2/).
Savestates store the write-protect tab and changed tracks. The source image
supplies the remaining tracks. Tests run with `[apple-disk]` and `[apple2]`.
