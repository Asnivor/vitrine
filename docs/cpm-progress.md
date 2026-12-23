# Portable CP/M machines: progress

Branch `cl/cpm`. Removed when the work is finished.

## Written
- Shared: `src/cores/cpm`, `src/devices/storage/floppy/formats/cpm`, the WD1002, the MM58167.
- Cores: `osborne`, `kaypro` (II, 4, 10, 2X, 1), `qx10` (two video cards), with tests.
- Cards, bezels, on-screen keyboards' style, shelf, what is typed to start, media tool, documents, notices.

## To check in the first builds
- The Kaypro keyboard's click (its level), the flashing characters' polarity, dim and bright on the Osborne.
- The Kaypro 4's disk `k4f-292.td0` with ROM 232 (else `kiv22/kiv-22.imd`); the system disks for the 2X and the 1.
- The QX-10's interrupts as CALLs in mode 0, the BIOS's reading of the 7201's vectors, the text's place in the screen's memory.
- Pictures of every bezel and on-screen keyboard; real programs from the disks; speed.

## Left
- The Kaypro 10's hard disk formatted by its own disk, then started from (a test).
- The Osborne Executive is written and waits for its first run: it stays only if it runs real software.
- `[allcores]`, the whole suite, a debug build; then the documents' status, and this file goes.
