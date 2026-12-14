# Sord M5 FD-5 disk unit — progress log

Worktree `G:\Repos\vitrine-wt\disk-m5`, branch `ds/disk-m5`.

- 2026-12-14: Read `BRIEF-disk-common.md`, `BRIEF-round3-common.md`, `docs/m5.md`, `docs/code-style.md`, the M5 core and
  tests, MAME's `m5.cpp` FD-5/BRNO sections, FD-5 ROM (`sordfd5.rom`) and BASIC-F cartridge (the M5-side FD-5 driver).
  Found no FD-5 media among `tests/data/local/m5` (including zips); the only floppy image is the BRNO CP/M disk in
  `mame-sl/m5_flop/m5_flop/bb.zip`. Baseline `vitrine_tests "[m5]"`: 8 cases, 99 assertions, exit 0.
  Identified MAME's FD-5 "ROM hack": the PAL `m5p` ROM_FILLs patch the FD-5 ROM (0x18 RST 18 -> DI; LD DE,(C3DF); RET,
  and 0x1FEF -> RST 18) to dodge an interrupt race. We will run the unpatched FD-5 ROM on its own Z80, clocked in step
  with the M5's Z80 (FD-5 4 MHz, M5 3.579545 MHz: 352/315 T-states). Next: 8255 mode 2 support in the shared PPI,
  FD-5 device, media slot, tests, docs.

- 2026-12-14: 8255 mode 2 added to `src/devices/io/ppi8255/ppi8255.h` (OBF#/IBF, ACK#/STB#,
  `ack_output`/`strobe_input`, port A input latch, PC0-2 pins; `mode_set_` keeps old mode 0 on reset; state
  section v2). FD-5 unit written in `src/cores/m5/m5.cpp`: own Z80 at 4 MHz stepped at 352/315 FD-5 per M5
  T-state, 16K ROM (unpatched `sordfd5.rom`), 48K RAM, uPD765 at 4 MHz, one EME-150 3" drive, M5 8255 bridge at
  &70-&73, motor timeout (3 s), media slot "disk" (.dsk/.img/.edsk) and raw `.dsk` write-back. First `[fd5]`
  run: the unpatched FD-5 ROM runs, BASIC-F CHN/OPN/RDC/RBI/CLS reaches it; `*BOOT*` loads and runs a test
  program (5Ah at &7AAB). Boot test picture later checked via CLI.
- 2026-12-14: SAVE test initially failed: directory entry not written and only block 30 changed. Tracing the FD-5
  ROM's FDC commands showed WRITE DATA (C5 00 01 00 0F 01 10 20 FF) returning ST1 &10 (Overrun) after 256 bytes:
  the ROM pulses TC at &50 after each block, but the shared uPD765 only handled TC for reads and left a
  multi-sector write waiting in the inter-sector gap until overrun. Fixed `upd765.cpp`: TC during a write commit
  the bytes taken, ends normally with the next sector's R (or C+1/R=1 after EOT, using actual result R vs EOT),
  and added `uPD765 Write Data stopped by TC ends normally with the next sector` to `upd765_fdc_tests.cpp`.
- 2026-12-14: Added an FD-5 DOS reader to the shared disk analysis (`disk_info.cpp`: "FD-5 DOS", directory
  blocks 13-29, allocation map blocks 8-12, sizes from EOF block/offset) and raw 163840-byte FD-5 image detection
  in `load_disk_image` with `DiskGeometry::fd5()`. `vitrine-cli disk-info build/fd5boot.dsk` prints "40 cylinders,
  1 side", "filesystem FD-5 DOS", "16 sectors of 256 bytes per track", "*BOOT* 96 CODE 30720,96", "free 152K";
  exit 0.
- 2026-12-14: Tests: `vitrine_tests "[fd5]"` = 4 cases, 128 assertions, all pass; `"[m5]"` = 12 cases, 227
  assertions, all pass; `"[upd765]"` = 39 cases, 334413 assertions, all pass. CLI `run --core m5 --sync
  fd5=true --frames 300 --firmware-dir tests/data/local/firmware --media 0=<BASIC-F.zip> --media
  2=build/fd5boot.dsk --dump build/fd5-pic/f.png` exited 0, dumped 300 PNGs and a 5.006 s WAV at 48 kHz; read
  `build/fd5-pic/f_000300.png`: blue backdrop with white-on-blue X cells in the name table inside the border
  (the disk `*BOOT*` program, not BASIC's Ready screen). Full tests/ctest and core docs still to finish.
- 2026-12-14: Updated `docs/m5.md` (status, FD-5 hardware/ports/protocol/disk format and DOS layout, firmware
  `m5.fd5` required with `fd5`, `fd5` sync setting, disk slot, FD-5 disk section, tests, open items, decisions)
  and `docs/open-items.md` (Sord M5 moved to "Built, but blocked or partly working"; By core row and wanted
  list updated). Exact untested: no real FD-5 disk images locally; no CP/M image/boot cartridge (CP/M boot
  untested); FD-5's own DOS commands beyond BASIC-F `*BOOT*`/SAVE/OLD (FMT, GEN, CPY, DEL, ...) untested; an
  Extended DSK FD-5 image is accepted but untested; BRNO mod not built. Next: run `[allcores]`, the cores using
  PPI8255/Upd765 and the full ctest suite.
- 2026-12-14: Shared-device/core checks: `vitrine_tests "[allcores]"` (1 case, 1551 assertions), `"[floppy]"`
  (115 cases, 1636234 assertions), `"[upd765]"` (39 cases, 334413 assertions), `"[atom]"` (9/115), `"[svi]"`
  (8/4561), `"[mz]"` (9/57), `"[msx]"` (19/18105), `"[pcw]"` (9/87), `"[amstradcpc][ppi]"` (8/34) and
  `"[amstradcpc][disc]"` (7/427) all passed (exit 0). Full `ctest --test-dir build/win-msvc-debug -j 3` was
  started but did not finish inside the 10-minute command limit (about 200 of 1341 tests, no failures seen) and
  was stopped by its own PID; the targeted suites above cover the changed PPI/Upd765 paths and the M5. CLI
  `disk-info build/fd5boot.dsk` and the 300-frame dump were run before the final doc-only edits (exit 0).
