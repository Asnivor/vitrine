# SVI core: progress log

A line at every checkpoint: what was done, the command and its result, what is next.

- 2026-12-13 start: read the brief, the repo rulebook, `docs/code-style.md`, the MSX core and doc, the MAME SVI
  references (driver, CAS, DSK, cards) and the service manual's memory map and I/O table. Decided the file layout:
  `svi.cpp` (machine), `keyboard.*`, `svi_disk.*` (SV-801), `sv806.*` (80 columns, if time), a new shared
  `devices/storage/tape/formats/svi_cas`. Next: write the skeleton (models, memory banks, ports, keyboard, VDP,
  PSG, PPI), register it, build.
- 2026-12-13 core skeleton builds: wrote `src/cores/svi/svi.cpp`, `keyboard.*`, registered the core, the SVI CAS
  format (`devices/storage/tape/formats/svi_cas`), the UI touch points. Build: `vitrine_cores` ok. Fixed the build
  cache: the harness's `GIT_CONFIG_VALUE_0` breaks vcpkg's `git show`; the build script must clear `GIT_CONFIG_*`
  and set `VCPKG_ROOT` *after* Enter-VsDevShell (the VS dev shell overrides it). Next: boot, keyboard, tape.
- 2026-12-13 the machine boots: all four models reach SV extended BASIC ("Ok" = codes &2F &4B); PRINT 6*7 shows
  42 (codes &14 &12). The BIOS's character codes are its own (digits &10-&19, '.' &0E, letters below 'P' at
  &21-&2F), so the tests read the name table's codes, not ASCII. `[svi]` 6 tests pass, `[allcores]` passes.
- 2026-12-13 cassette: found the cause of a stalled load: the SVI's cassette interface inverts the signal, and the
  BIOS reader times from rising edge to rising edge (bit high+low). With the inversion, a real-time CLOAD of the
  TOSEC `Armoured Assault` finishes in 388 frames; accelerated, 103, and LIST shows the same program. Next: the
  80-column card and the SV-801 disk controller, then docs.
- 2026-12-13 the SV-801 disk controller: `src/cores/svi/disk.*` (a WD1793 and two 5.25" drives at ports &30-&38, and
  MAME's .dsk layout laid down as MFM), the disk media slots and drive services. The first test showed the FDC's
  ports reading &FF: `in`/`out` decoded only the internal ports (bit 7 set); routed &30-&38. A cartridge test program
  restores, reads track 0 sector 1 (the image's pattern), copies it and writes sector 2; `written()` returns the .dsk
  with both sectors. `[svi]` 8 tests pass; `[svi_cas]` 3. Next: the docs, the notices and the full suite.
- 2026-12-13 docs and licences: `docs/svi.md`, `src/cores/svi/README.md`, the index row, the THIRD-PARTY-NOTICES rows
  (MAME's driver GPL-2.0+ under the GPL; its CAS/DSK formats BSD-3 with `licenses/MAME-svi-BSD-3-Clause.txt`), the UI
  touch points (`.osk.svi`, the key size, the TV bezel). The hidden `[.svitape]` tool was removed; `[.svidump]`
  remains. The full ctest was started in the background (`ctest-svi.log`): 1199 tests, `-j 3`.
- 2026-12-13 full suite: `ctest --test-dir build/win-msvc-debug -j 3` ran 1199 tests: 1198 passed, 1 failed — the
  on-screen keyboard's check crashed because the SVI-328's keypad layout used four rows but only three were added
  (an out-of-bounds write). Fixed (`keyboard.cpp` adds four); the test then passed, with `[svi]`, `[svi_cas]`,
  `[allcores]` and `[osk]`. The hidden `[.sviroms]` survey: all five local game cartridges draw their screens (Music
  Mentor about 49,000 pixels), the 2K character-set ROM none.
