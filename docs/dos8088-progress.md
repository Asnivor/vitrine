# The 8086 and 8088 machines that aren't PCs: progress

A working log for the branch `cl/dos8088`; it goes when the work is done.

- [ ] ACT Apricot PC, Xi, F1, F2, Portable: `src/cores/apricot`. Written with its document, none of it built yet. To
  come: what the first build shows. The F1 may start disks whose label says 2 or 5 at byte 11 (`netf13` A, C,
  D). The Portable's ROM and disks came on 2026-12-24.
- [ ] Victor 9000 (Sirius 1): `src/cores/victor9000`. Written with its document, none of it built yet. To come: what the
  first build shows, and perhaps the hard disk (MAME's `victor9k_hdc.cpp`).
- [ ] Zenith Z-100: `src/cores/z100`. Written with its document, none of it built yet. To come: what the first build
  shows. Its disks are in `tests/data/local/z100/unpacked`. If none of them starts, it isn't offered, and goes back
  into `remaining-machines.md`.
- [ ] NEC PC-100: only if real software is found; none is here.
- [ ] `docs/media-library.md`: which of these disks' files the media tool reads, once there is a build to try.
- Not offered: the Apricot F10 (its hard disk's controller isn't known).
- Shared additions: `Z80Dart`'s synchronous modes, `Scn2661` (new), `I8085::call_interrupt()`, `Mcs48::p2_pins()`,
  `I8086Unit`'s optional `bus_ready()`.
- Cards: done for the Apricots (the Portable its own, a XEN-xi for the others) and the Z-100 (a Z-89). None for the
  Victor 9000: Commons has no photograph of one, nor of anything that looks like it, so the launcher shows its name.
- A merge fault cost the builds asked for before 824ce9a: `src/cores/CMakeLists.txt` had two lines joined.
