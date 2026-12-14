# Sharp MZ disks — progress log (2026-12-14)

Worker brief: add the MZ-1E05 (MZ-700, main goal) and MZ-80FD (MZ-80K, second) floppy interfaces to
the `mz` core. Not the Quick Disk (main session). Worktree `G:\Repos\vitrine-wt\disk-mz`, branch
`ds/disk-mz`. Local media are in `tests/data/local/mz/unicard/...`; local firmware in
`tests/data/local/firmware/mz/`.

- Read `BRIEF-disk-common.md`, `BRIEF-round3-common.md`, `docs/code-style.md`, `docs/mz.md`,
  `src/cores/mz/`, the MZ-1E05 disassembly and mzdisk's FSMZ/CP/M/MRS headers. Confirmed the MZ-700
  monitor's `F` command at &00FF checks `(F000)` and jumps to the option ROM; the MZ-80K monitor's
  `FD` command at &0177 does the same. Parsed the four Extended CPC DSK samples and found the
  inverted `IPLPRO`/FSMZ structures, with the FSMZ boot block on DSK side 1 whose sector IDs have
  H = 0 (the MZ-1E05 head-latch bit 0 selects that flux side).
- Added to the shared `Wd1772` (small, backwards compatible): `set_inverted_bus` (complement every
  register read/write) and `set_1791` (WD1791/MB8876: 1793 IBM sector lengths, external motor, 1770
  step rates, READY in status bit 7 from the drive's disk/motor/speed). Documented in its README and
  tested in `wd1772_tests.cpp`.
- Implemented the MZ-1E05 in `src/cores/mz/mz.cpp`: `floppy` sync setting (`None`, `MZ-1E05`,
  `MZ-80FD`), `mz.1e05` firmware declaration/load, option ROM at F000–FFFF, ports D8–DB through the
  inverted-bus WD1772, DC motor/drive latch and DD head latch, FDC clock in 64-cycle slices flushed
  on register access, two 5.25" drive slots `drive_0`/`drive_1`, write-back via `written`,
  `DriveActivity`/`DriveLight`/`DiskInfo`, savestates including `sync_writes`, reset.
- Added FSMZ, MZ CP/M (SD/HD) and MRS catalogue readers to the shared
  `devices/storage/floppy/analysis/disk_info.cpp` (behaviour from mzdisk; notice added to
  `THIRD-PARTY-NOTICES.md`). `vitrine-cli disk-info` lists the MZ-800 BASIC FSMZ disk (5 files,
  170K free), CP/M 4.1 SD (53 files, 346K free) and Martin 1.44M HD (free 600K). Lemmings' directory
  is not a readable CP/M directory (empty catalogue).
- Tried booting the MZ-800 Disk BASIC 2Z046 through the MZ-1E05 ROM on the MZ-700: the ROM prints
  `IPL IS LOADING MZ.2Z046`, loads all 45,056 bytes and jumps to 0, but the MZ-800 Disk BASIC then
  runs into MZ-800-only hardware (ports D3/FD/FE, memory mapping) and halts at HALT (&008B). No
  MZ-700 disk software/images survive locally, so tests boot generated FSMZ disks through the real
  ROM: one payload writes a new directory sector (Read/Write Sector), another formats a whole
  16 × 256-byte track with Write Track; both catalogue `NEWFILE`, round-trip write-back as EDSK and
  survive savestate restore. Determinism replay with the floppy fitted passes.
- Implemented the MZ-80FD: `mz.80kfd` ROM loaded at F000–F3FF, `FD` command path, ports F8–FB
  modelled from the ROM (F8 drive select on read, F9 track/side and status, FA command/result &70
  read stream, FB data), 35 cylinders × 2 sides × 16 × 128-byte FM sectors; raw `.dsk` of 143,360
  bytes builds a FluxDisk; a synthetic disk boots through the ROM to a payload at &9800. Write and
  format commands are open (no ROM code or images); documented as such.
- Commands/results: `./scripts/build.ps1 -NoTest -Target vitrine_tests` and `vitrine_cli` (exit 0)
  run with `GIT_CONFIG_*` unset (the bash environment's empty `GIT_CONFIG_VALUE_0` breaks vcpkg's
  git). `vitrine_tests.exe "[mz]"` -> 120 assertions / 17 cases pass; `"[mzdisk]"` -> 63 assertions /
  8 cases pass; `"[floppy]"` -> 1,618,659 assertions / 116 cases pass.
- Docs updated: `docs/mz.md` (status, Floppy disks section, firmware table, references, checks and
  limits, Decisions), `docs/open-items.md` (Disk systems row moved to built/blocked and Sharp MZ
  headline), `docs/README.md` index row, shared README and notices.
- Built the CLI and ran it with the MZ-1E05 and the sample MZ-800 BASIC DSK through a Lua script
  (`F`, CR), dumping `build/tmp/shots/mz.png`; inspected `mz_000150.png`: `**  MONITOR 1Z-013A  **`,
  `*F`, `IPL IS LOADING MZ-2Z046` in white on the blue screen within the black border.
- Final checks: `vitrine_tests.exe "[mz]"` -> 120 assertions / 17 cases pass; `"[mzdisk]"` -> 63
  assertions / 8 cases pass; `"[floppy]"` -> 1,618,659 assertions / 116 cases pass; `"[allcores]"`
  -> 1,551 assertions / 1 case pass. `ctest --test-dir build/win-msvc-debug -j 3` was started but
  exceeded the 10-minute command limit (the full suite is long); no process from this worktree was
  left running. Also fixed a typo in the references and restyled the test payload builders to one
  statement per line.
- What is left: a real MZ-700 disk DOS/image (to run rather than the generated FSMZ boot disks);
  MZ-80FD write/format and real images; MZ-1E14 Quick Disk and MZ-800/1500 (out of scope);
  exact MB8876 READY/drive timing beyond the ROM poll; a full ctest run on an idle machine.
