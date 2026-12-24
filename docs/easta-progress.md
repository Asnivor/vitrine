# IQ 151, Ondra, Juku and A 5105: progress

Working document of branch `cl/easta`; removed in its last commit.

- **IQ 151:** core, media, tests, cards written.
- **Ondra:** core, media, tests, cards written; loading keys to check with real tapes.
- **Juku:** core, media, tests, card written.
- **A 5105:** core, media (cassette, BAS, disks with SCPX), tests, card written.

**Shared changes:** `DiskGeometry::fm`; `Z80TapeSkip::PollLoop::step`; `DiskLight` in `disk_station.h`; the AnaDisk reader; CP/M of Robotron's 800K disks.

**Built last:** 6158cba: 504 passed, 4 failed. All four are mended since, merge/night (96c3030) is merged, and each core has
its test ROM (`tests/roms/<core>`), run so far only with a patched scratch copy of that program.

**To do:**

1. With the next build: `vitrine-cli test-rom tests/roms/<core> --update` for the four, after a look at the pictures.
2. The IQ 151's CP/M disks, whose reads overran because the disks went on turning during a refresh.
3. `docs/firmware.md` with `vitrine-cli firmware --markdown`, the Status lines, then the `suite` and `debug` builds.

**Taken from other branches unchanged:** `tools/testrom/cpu_8080.py` (cl/boards), `tests/roms/common/ram8080.asm` and
`text8080.asm` (cl/s100). New and shared: `common/lowram.asm`, `common/screen8080.asm`.

**The Ondra+ ROM isn't shipped**: it contains ViLi and Tesla's BASIC, which its MIT licence can't cover (`docs/ondra.md`,
section 4).
