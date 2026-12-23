# Japanese Z80 machines: progress

Branch `cl/japanz80`. Removed when the work is finished.

| Machine | State |
|---|---|
| Sanyo PHC-25 | Written with its tape format, tests and registration; not built yet |
| Bandai RX-78 | The same |
| Sony SMC-777, SMC-777C | The same. How its system loads from tape isn't known yet |
| Casio FP-1100 | The same, with a uPD7801, a uPD765 disk station and a way to hurry the tape |
| Casio FP-1000 | Its main ROM isn't dumped: can't be offered |
| Mitsubishi Multi 8 | Last; no software list |

Left for all: documents, cards, the on-screen keyboards' styles, and what the first build shows.

Missing: the Japanese PHC-25's character ROM `022_04a.ic6` (4096 bytes, CRC ddb24f2b, SHA-1
88b5095a5d3f09f9f508c8779c02823a887b7ba6); any SMC-70 ROM.

Test media: `tests/data/local/japanz80/<machine>/`, unpacked from the archives beside them.
