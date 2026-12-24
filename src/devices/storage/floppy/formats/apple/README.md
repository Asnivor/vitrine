<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple disk images

DOS-order .do and .dsk and ProDOS-order .po images produce circular 6-and-2 GCR
streams. Many ProDOS and SOS disks are in files named for the other order: where the
volume's directory lies in the file (400h or B00h) settles it, and an export keeps the
file's own order. The writer emits 4-and-4 addresses, 10-bit sync words, address and data
prologues, epilogues and running XOR checksums. An export requires all sixteen
valid sectors of each dirty track. NIB tracks preserve the input eight-bit cells.
WOZ 1 and 2 retain their quarter-track map and track lengths. WOZ 2 applies the
INFO chunk's cell timing. Exports write changed tracks at their original byte
offsets and update the CRC. Flux-timing chunks require a separate decoder.

Vitrine code based on *Beneath Apple DOS* and the
[WOZ disk image reference](https://applesaucefdc.com/woz/reference2/).
Savestates store the write-protect tab and changed tracks. The source image
supplies the remaining tracks. Tests run with `[apple-disk]` and `[apple2]`.

## 3.5" disks

`Image::load(data, extension, Medium::Inch35)` takes 400K and 800K sector images (`.po`, `.dsk`, `.2mg`, and DiskCopy
4.2) and 3.5" WOZ files. `sony_gcr` makes and reads the zoned GCR tracks: 12 to 8 sectors a side, 6-and-2 data with
three carried checksums. Written from *Inside Macintosh* and the Apple IIGS's own reading of real disks: every sector of
an original's WOZ decodes. The tag bytes are written as zeros and not kept.

`two_img` reads a 2IMG file's header, for all three of its orders; 5.25" 2MG files work too. An export keeps the header,
the comment and the creator's data as they were.
