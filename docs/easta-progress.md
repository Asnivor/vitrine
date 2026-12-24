# IQ 151, Ondra, Juku and A 5105: progress

Working document of branch `cl/easta`; removed in its last commit.

- **IQ 151:** core, media, tests, cards written.
- **Ondra:** core, media, tests, cards written; loading keys to check with real tapes.
- **Juku:** core, media, tests, card written.
- **A 5105:** core, media (cassette, BAS, disks with SCPX), tests, card written.

**Shared changes:** `DiskGeometry::fm`; `Z80TapeSkip::PollLoop::step`; `DiskLight` in `disk_station.h`; the AnaDisk reader; CP/M of Robotron's 800K disks.

**Built last:** d0abf4e: 551 passed, 2 failed (the digests, recorded since; the CP/M test, whose disk is made for 32K while the
test had 64K). Since then merge/night is merged again and the shelf picks the RAM by the disk.

**To do:** the `suite` and `debug` builds.

**Taken from other branches unchanged:** `tools/testrom/cpu_8080.py` (cl/boards), `tests/roms/common/ram8080.asm` and
`text8080.asm` (cl/s100). New and shared: `common/lowram.asm`, `common/screen8080.asm`.

**The Ondra+ ROM isn't shipped**: it contains ViLi and Tesla's BASIC, which its MIT licence can't cover (`docs/ondra.md`,
section 4).
