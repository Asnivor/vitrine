# 68000 machines: progress (working notes)

For whoever resumes this group (`cl/m68kbox`, tree `G:\Repos\vitrine-wt\w-m68kbox`). Briefs: `BRIEF-cl-common4.md`,
`BRIEF-cl-m68kbox.md` beside the tree. The main session builds; ask with a `BUILD m68kbox <commit> ...` line.

Order: Sage II, then Corvus Concept; ask before the Dimension 68000 and the ABC 1600.

## Sage II (`sage2`)

- 2026-12-26: core, tests, test ROM (no digests yet) and documents written; **first build asked for, nothing has run**.
- Local files: ROMs in `tests/data/local/firmware/sage2/`; disks unpacked to `tests/data/local/m68kbox/sage2-disks/`
  (`cpm68k/master-c.imd` boots CP/M-68K, `psysiv13/system.imd` the p-System IV.13, `psysiv21/dk0134b.imd` IV.21).
- To check with the first build, in this order:
  1. `vitrine-cli run --core sage2 --frames 600 --dump` pictures: the ROM's banner, "RAM Size = 512K", "Put in BOOT
     disk". If nothing shows, trace the 8251 at `FFC071`.
  2. Each disk to its prompt; what the p-System sends for cursor addressing decides the terminal's default type.
  3. The tests' guessed words (the debugger's command, the filer's prompts) against what the screen shows.
  4. `test-rom tests/roms/sage2 --pictures`, then the TIMERS, DISK and KEYS numbers into `test.json`, then `--update`.
- Still to do after that: the card (`ui/models/sage2/sage2.png`; Commons' search was too busy on the first tries),
  `ui/models/README.md`, speed (at least 1.5 times real time), the full suite once, a debug build once.
- Facts found in the ROM (addresses are the ROM's): memory sized by write and read at `01A2`; terminal set up at `02A0`
  (U75 counter 1, mode 3, divisor from J7; 8251 mode 6E or 7E, command 25); disk bytes taken by polling FDI in the second
  8255 at `1672`, then TC pulsed; the controller is reset and let go at `1788`. The systems' BIOS programs the 8259
  with 12, 00, mask, and its handler sends the poll command 0C and then 20.

## Corvus Concept, Dimension 68000, ABC 1600

Not started.
