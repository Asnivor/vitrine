# The 8086 and 8088 machines that aren't PCs: progress

A working log for the branch `cl/dos8088`; it goes when the work is done.

- [ ] ACT Apricot PC and Xi: `src/cores/apricot`. Written: the 8089, Apridisk, the core. To come: what the first build
  shows, the Xi's hard disk (WD1010), the card, `docs/apricot.md`.
- [ ] Victor 9000 (Sirius 1): `src/cores/victor9000`. Written: the MC6852, the HC-55516, the disks, the core with the
  8048 and 8021 running their own ROMs. To come: what the first build shows, the card, `docs/victor9000.md`, the hard
  disk (MAME's `victor9k_hdc.cpp`, a DMA board and an S1410).
- [ ] Apricot F1, F2, F10; the Portable has no ROM here.
- [ ] Zenith Z-100, NEC PC-100: only if real software starts.
