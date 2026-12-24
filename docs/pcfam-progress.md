# IBM PC family: progress (removed when the work is done)

Branch `cl/pcfam`. Brief: `BRIEF-cl-pcfam.md` beside the worktree. Builds are asked of "main". The first build ran on 23 December.

1. Tandy 1000 TX, TL and SL/2: written (`Tandy286Board`, `sound/pssj`). To do: DeskMate, a program for the converter.
2. Amstrad PC1640: written (`iga.*`).
3. Olivetti M24: written (`m24_video.*`, `m24_system.*`, `rtc/mm58174`). To do: its mouse with a driver.
4. Gravis UltraSound and the PS/2 mouse: written, with one Award BIOS (306gcd00.awd). ATAPI audio existed (`AtBoard::mix_disc`).
5. The faults: all five explained, none in the emulation; `docs/ibmpc.md` section 9, "What a title needs".
6. Cards, shelf, `docs/ibmpc.md`, `docs/firmware.md`: done but for sections 9 and 10 (what was seen working, and speeds), which need the build.
7. `src/host/typing/loading.cpp`: written (`pc_disk`). `pc_frames_to_dos` was measured for the old models; measure 1000tx, 1000tl,
   1000sl2, pc1640 and m24 (they have the slowest figure now), and see whether the TL and SL/2 can use the DOS in their ROM.
8. Found on the way: the clones stopped at "CMOS memory size mismatch" with 16 MB. Mended in `AtBoard::write_configuration`.
9. Added on 24 December: the AT of November 1985, IBM's hard disk adapter, the 6300's BIOS, Landmark as a BIOS. To do: run Landmark on
   the 5150, 5160 and 5170 and CheckIt 3.0 (`tests/data/local/pcfam`), mend what they find, and put the results in `docs/ibmpc.md` section 10.

## Stopped for the usage limit, 24 December 2026

Nothing after 6e3c884 has been built. No run of mine is left going.

- **Super Boulder Dash** (Electronic Arts) runs wild after EA's logo on the 5150, 5160, PC1512 and 1000 SX, and did so in every older program
  tried (`old-cli`, 1223, 686), so it is not from the fitted waits. Probable cause, not yet checked in our code: its loader
  (F12Dh to F175h) reads a random even sector of track 15, all with deleted marks, and wants bit 6 (control mark) in ST2. The BIOS reads with
  SK = 1; the uPD765's data sheet says a skipped deleted sector still sets CM. Ours seems to read the next sector and leave CM clear. Next: look in
  `src/devices/storage/floppy/controllers/upd765`, mend with a test, and run it again.
- `docs/ibmpc.md` section 9 lists that game as working to its title and with its protection: put right if the mend doesn't make it so.
- Also there before the waits were fitted: Dunzhin stays at "Now Loading" on the PC1512 (runs on the 5160); One-on-One's help screen is garbled on the SX
  (right on the 5160). Causes not looked for.
- Mini-Putt: "Non-System disk" on the 5160, only a cursor on the PC1512 and SX. It may need DOS started first (section 9 on disks without DOS); not tried.
- Then: UltraSound software (Epic Pinball's installer wants `Y`), booters in section 9, open items in section 11, sources, this file removed,
  the final commit with the full filter, `debug` and `suite` once, the timing table.
