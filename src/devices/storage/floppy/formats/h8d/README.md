# H8D

The disks of Heath's H-17 drives (`src/cores/heathkit`): ten hard sectors of 256 bytes, 40 or 80 tracks, one side or two.
The image is the data alone. `read_h8d` makes the track around it as a `HardSectorDisk`, in the layout the H-17's own ROM
writes: 15 zeroes, FDh, volume, track, sector and their check; 12 zeroes, FDh, the data and its check. `write_h8d` reads
the sectors back.

- 204,800 bytes are 40 tracks on two sides, unless HDOS's label (the tenth sector) says 80 on one.
- The volume is HDOS's own, from the label; the first track's is 0 on every disk. Other systems' disks have 0 throughout.
- Not read: images of 102 or 204 tracks, which are empty disks for other drives and drivers.

Written for Vitrine. The sectors' layout and check are from the ROM (Heath 444-19), disassembled; the image format and the
label's flags from the disks in circulation. No code was taken from anywhere.

Tests: `tests/h8d_tests.cpp`, tag `[h8d]`.
