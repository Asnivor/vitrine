# Group x86b: progress (a working file, removed at the end)

Branch `cl/x86b`, tree `G:\Repos\vitrine-wt\w-x86b`. Brief: `G:\Repos\vitrine-wt\BRIEF-cl-x86b.md`. Order: DMV, RC759, MZ-5500,
Tandy 2000, A 7150. The worker never builds: it commits and asks the main session (see the common brief).

## State (2026-12-26)

| Machine | Core | State |
|---|---|---|
| NCR Decision Mate V | `dmv` | written with tests, documents and test ROM; **not built yet**. Needs `dmv_kbmcu.bin` and `dmv_int_8088_32167.bin` |
| RC759 Piccoline | `rc759` | not started (needs an 82730, which the tree lacks) |
| Sharp MZ-5500 | `mz5500` | not started |
| Tandy 2000 | `tandy2000` | not started. The two BIOS ROMs are good dumps; the keyboard's 8048 is undumped (MAME has it as logic), the PLDs too |
| Robotron A 7150 | `a7150` | not started |

## Where things are

- MAME's sources read for these are fetched to the scratch folder, not kept. Licences: `dmv*`, `tandy2k*`, `mz5500`, `a7150`,
  `i82730` are BSD-3-Clause; `rc759.cpp` and `rc759_kbd.cpp` are GPL-2.0-or-later.
- Local media: `tests/data/local/x86b/dmv/disks/<title>/` (MAME's software list, unpacked); firmware in
  `tests/data/local/firmware/dmv/`.
- After the first build: run `vitrine-cli test-rom tests/roms/dmv --pictures <dir>`, look, pin what the ROM writes in
  `test.json`'s `wanted`, then `--update` for the digests.

## To do for the DMV after its first build

- Look at the pictures of both boards; check the frame is 50 Hz and the sound's length.
- CP/M-80 from `cpm80/cpm80a_580sys.td0`; games; with the K230 ROM, CP/M-86 and MS-DOS 2.11.
- The launcher's card (`ui/models/dmv/dmv.png`) and its rows in `ui/models/README.md` and THIRD-PARTY-NOTICES.
- `docs/machine-checklist.md` and `docs/remaining-machines.md` once it runs software.
- The media tool: the CP/M disk parameters of the machine.
