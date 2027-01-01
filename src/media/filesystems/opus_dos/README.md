<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Opus Discovery

The Opus Discovery's: sectors of 256 bytes, the first about the disk itself, the rest counted from 0 as blocks. The
directory starts at block 0, with an entry of its own for the room it takes and the disk's name. An entry has the
bytes used in the file's last block, less one; its first and last block; and its name. The one that starts at the
disk's last block and ends at FFFF ends the directory. A file SAVEd from BASIC begins with a tape header's numbers.
Worked out from TOSEC's disks.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`opus_dos_damage_tests.cpp`, `opus_dos_edit_tests.cpp` in `tests/unit/media`.
