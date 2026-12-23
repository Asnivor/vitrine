# The 8086 and 8088 machines that aren't PCs: progress

A working log for the branch `cl/dos8088`; it goes when the work is done.

- [ ] ACT Apricot PC, Xi, F1, F2: `src/cores/apricot`. Written with its document, none of it built yet. To come: what the
  first build shows, the cards. The F1 may start disks whose label says 2 or 5 at byte 11 (`netf13` A, C, D).
- [ ] Victor 9000 (Sirius 1): `src/cores/victor9000`. Written with its document, none of it built yet. To come: what the
  first build shows, the card, its rows in `docs/firmware.md`, and perhaps the hard disk (MAME's `victor9k_hdc.cpp`).
- [ ] Zenith Z-100, NEC PC-100: only if real software starts; no disk of either is here.
- Not offered: the Apricot Portable (no ROM here) and the F10 (its hard disk's controller isn't known).
- Cards: Commons' search answered "too busy" all evening of 2026-12-23. By category and by name it has no Apricot PC, F1
  or Victor 9000, only an Apricot XEN-i and a NEC PC-100. Try its search again.
- First build asked for: b7c7697.
