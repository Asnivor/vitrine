# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Makes disk.dsk: one side of two tracks with ten sectors of 512 bytes. It begins as the Super-80 DOS's disks do, so the Start Disk
# button starts it: a program of three sectors at 3000 that writes "STARTED" to 0200 and stops. The test ROM reads the first
# sector and writes the last. Run it in this folder.
import struct

SIZE, SECTORS, TRACKS = 512, 10, 2
LOAD, HEADER = 0x3000, 20
program = bytes([0x21, 0x0E, 0x30, 0x11, 0x00, 0x02, 0x01, 0x08, 0x00, 0xED, 0xB0, 0xF3, 0x18, 0xFE]) + b"STARTED\0"
system = b"<<< DOS >>> " + struct.pack("<HH", LOAD, LOAD + 3 * SIZE - HEADER - 1) + bytes(4) + program
data = bytearray((n * 7 + n // SIZE) & 0xFF for n in range(SIZE * SECTORS * TRACKS))
data[: len(system)] = system

track_size = 256 + SIZE * SECTORS
image = bytearray(b"EXTENDED CPC DSK File\r\nDisk-Info\r\n".ljust(48, b"\0"))
image += struct.pack("<BBH", TRACKS, 1, 0) + bytes([track_size >> 8] * TRACKS)
image = image.ljust(256, b"\0")
for track in range(TRACKS):
    head = b"Track-Info\r\n".ljust(16, b"\0") + bytes([track, 0, 0, 0, 2, SECTORS, 30, 0xE5])
    for sector in range(SECTORS):
        head += struct.pack("<BBBBBBH", track, 0, sector + 1, 2, 0, 0, SIZE)
    image += head.ljust(256, b"\0") + data[track * SECTORS * SIZE : (track + 1) * SECTORS * SIZE]
open("disk.dsk", "wb").write(image)
