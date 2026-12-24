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
