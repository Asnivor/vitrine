# Japanese Z80 machines: progress

Branch `cl/japanz80`. Removed when the work is finished.

| Machine | State |
|---|---|
| Sanyo PHC-25 | Works, with its tape format |
| Bandai RX-78 | The same |
| Sony SMC-777, SMC-777C | Works, disks and tape |
| Casio FP-1100 | The same, with a uPD7801, a uPD765 disk station and a way to hurry the tape |
| Casio FP-1000 | Its main ROM isn't dumped: can't be offered |
| Mitsubishi MULTI 8 | The same; TOSEC's Ruptus and Cross Chase are its software. MAME's three tapes are missing |

Documents, READMEs, rows and the on-screen keyboards' styles are written; no card is possible (no free photographs).
Not built yet: what follows c287a04 (the PHC-25's two screen pages in `loading.cpp`, with its test).

Left: what the build of c287a04 shows; screenshots of the on-screen keyboards, what the documents say was checked, the full suite and the debug build.

All five start in the third build (7539b51): 11 tests failed, whose causes are mended. The SMC-777 saves to tape and
loads through S-OS SWORD; the skip learnt its two waits.

Missing: any SMC-70 ROM.

Test media: `tests/data/local/japanz80/<machine>/`, unpacked from the archives beside them.
