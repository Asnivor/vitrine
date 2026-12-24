# Japanese Z80 machines: progress

Branch `cl/japanz80`. Removed when the work is finished.

| Machine | State |
|---|---|
| Sanyo PHC-25 | Written with its tape format, tests and registration; not built yet |
| Bandai RX-78 | The same |
| Sony SMC-777, SMC-777C | The same. How its system loads from tape isn't known yet |
| Casio FP-1100 | The same, with a uPD7801, a uPD765 disk station and a way to hurry the tape |
| Casio FP-1000 | Its main ROM isn't dumped: can't be offered |
| Mitsubishi MULTI 8 | The same; TOSEC's Ruptus and Cross Chase are its software. MAME's three tapes are missing |

Documents, READMEs, rows and the on-screen keyboards' styles are written; no card is possible (no free photographs).
Left: what the first build shows, how the SMC-777 loads from tape, screenshots
of the keyboards, and what the documents say was checked.

Missing: any SMC-70 ROM. The first build of the merged branch is to check that the Japanese PHC-25 starts, and the
SMC-777's kanji ROM.

The second build (280a9bc): all five start, 17 tests failed. Their causes are mended and wait for the third build.

The SMC-777 saw no disk in it either (its motor); mended too. Hurried and real-time tapes give the same memory on the
RX-78 and the FP-1100, by hand.

Test media: `tests/data/local/japanz80/<machine>/`, unpacked from the archives beside them.
