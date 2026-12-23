# Japanese Z80 machines: progress

Branch `cl/japanz80`. Removed when the work is finished.

| Machine | State |
|---|---|
| Sanyo PHC-25 | Written with its tape format, tests and registration; not built yet. Left: docs, card, on-screen keyboard's style |
| Bandai RX-78 | Next |
| Sony SMC-777 | |
| Casio FP-1100, FP-1000 | Needs a uPD7801 |
| Mitsubishi Multi 8 | Last; no software list |

Missing: the Japanese PHC-25's character ROM `022_04a.ic6` (4096 bytes, CRC ddb24f2b, SHA-1
88b5095a5d3f09f9f508c8779c02823a887b7ba6); any SMC-70 ROM.

Test media: `tests/data/local/japanz80/<machine>/`, unpacked from the archives beside them.
