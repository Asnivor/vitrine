# IQ 151, Ondra, Juku and A 5105: progress

Working document of branch `cl/easta`; removed in its last commit.

- **IQ 151:** core, media, tests, cards written.
- **Ondra:** core, media, tests, cards written; loading keys to check with real tapes.
- **Juku:** core, media, tests, card written.
- **A 5105:** core, media (cassette, BAS, disks with SCPX), tests, card written.

**Shared changes:** `DiskGeometry::fm`; `Z80TapeSkip::PollLoop::step`; `DiskLight` in `disk_station.h`; the AnaDisk reader; CP/M of Robotron's 800K disks.

**Never compiled** before the first build request.

**Documents** of all four are written; each section 8 waits for the first runs. `docs/firmware.md` waits for
`vitrine-cli firmware --markdown`.

**The Ondra+ ROM isn't shipped**: it contains ViLi and Tesla's BASIC, which its MIT licence can't cover (`docs/ondra.md`,
section 4).

**CP/M disks, when `cl/cpm` is merged**: `robotron_shape` in `cpm.cpp` goes, and these rows go into `cpm_disks.cpp`:

- `robotron-800`, a5105: 80 cylinders, 2 sides, 5 x 1024 from 1, 4 tracks reserved, blocks of 2048, 2 for 128 names.
- `iq151`: 77 cylinders, 1 side, 26 x 128 from 1, FM, 2 tracks reserved, skew 6, blocks of 1024, 2 for 64 names.
- `juku`: 80 cylinders, 2 sides, 10 x 512 from 1, 2 tracks reserved, skew 2, blocks of 4096, 1 for 128 names; CP/M has all
  of side 0 before side 1, which needs a new flag.

The format `cpmdisk` in the registry names its machines and takes any image that such a row fits, whatever its extension: it
must be kept to its own machines, or it claims `.juk` and `.iqd`.
