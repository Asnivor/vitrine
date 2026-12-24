# The 8086 and 8088 machines that aren't PCs: progress

A working log for the branch `cl/dos8088`; it goes when the work is done.

First built at da6c192. "Seen" is with that build, "to see" waits for the next one.

- [ ] ACT Apricot PC, Xi, F1, F2, Portable: `src/cores/apricot`. Seen on the PC: MS-DOS 2.0, 2.11 and 3.10, Quest (keys,
  sound), the demonstration pictures, SuperCalc's disk in drive B, replays. On the Xi with a blank hard disk: Quest and
  MS-DOS 3.10. On the Portable, with its ROM patched in memory as the core now is: MS-DOS 3.10. To see: the last column,
  the Xi with no hard disk, the F1 and F2 (their interrupts and colours were wrong), SuperCalc itself (`B:` first).
- [ ] Victor 9000 (Sirius 1): `src/cores/victor9000`. The ROM hung on pins that read high; to see: everything, and the
  speed (95 to 114 frames a second of 76 before). Perhaps the hard disk (MAME's `victor9k_hdc.cpp`).
- [ ] Zenith Z-100: `src/cores/z100`. Seen: Z-DOS, MS-DOS 2.21 and 3.10, CP/M Plus on the 8085, Zenith's diagnostics, both
  drives, typing, the bell, replays; about 170 frames a second. To see: CP/M-85 and CP/M-86, which needed the WD1793's
  interrupt at the index pulse, then the games on CP/M disks.
- [ ] NEC PC-100: only if real software is found; none is here.
- [ ] `docs/media-library.md`: which of these disks' files the media tool reads, once there is a build to try.
- Not offered: the Apricot F10 (its hard disk's controller isn't known).
- Shared additions: `Z80Dart`'s synchronous modes, `Scn2661` (new), `I8085::call_interrupt()`, `Mcs48::p2_pins()`,
  `I8086Unit`'s optional `bus_ready()`, `Wd1793`'s Force Interrupt at the index pulse.
- Cards: the Portable has its own. The PC, Xi, F1, F2, Victor 9000 and Z-100
  have none: Commons has no photograph of them (`ui/models/README.md`).
- To watch in the first run: whether the PC's ROM setting up its 8255 leaves a stray character in the printer's output.
- A merge fault cost the builds asked for before 824ce9a: `src/cores/CMakeLists.txt` had two lines joined.
- Merged merge/night at e21876e. `tests/media/starts.txt` has `open` for the Victor's drive and the Xi's hard disk: settle
  them with the next build.
- Merged merge/night again at faf080c. The three cores have test ROMs (`tests/roms`), tried with the program of da6c192. They
  have no digests yet: `vitrine-cli test-rom tests/roms/<core> --pictures out`, look, then `--update`, with the next build. New
  in it: the Victor's picture count, motor controller and GCR table, and the F1's interrupts, which that program can't do.
- `docs/remaining-machines.md` still names the Apricot F1, until it has started a disk.
