# Group x86b: progress (a working file, removed at the end)

Branch `cl/x86b`, tree `G:\Repos\vitrine-wt\w-x86b`. Brief: `G:\Repos\vitrine-wt\BRIEF-cl-x86b.md`. Order: DMV, RC759, MZ-5500,
Tandy 2000, A 7150. The worker never builds: it commits and asks the main session (see the common brief).

## State (2026-12-26)

| Machine | Core | State |
|---|---|---|
| NCR Decision Mate V | `dmv` | CP/M-80 runs; CP/M-86 and MS-DOS start but lost characters until the uPD7220's clock was mended (in the tree, not yet built). Test ROM passes; **its digests are to be pinned from the next build** (`test-rom tests/roms/dmv --update`) |
| RC759 Piccoline | `rc759` | not started (needs an 82730, which the tree lacks; MAME's driver doesn't run software) |
| Sharp MZ-5500 | `mz5500` | not started: MAME's driver has no keyboard and no video registers, and the technical manual is on a site that refuses scripts. No software is here either |
| Tandy 2000 | `tandy2000` | MS-DOS and Lotus 1-2-3 run; test ROM pinned. Left: more software, the hard disk model |
| Robotron A 7150 | `a7150` | not started: needs the KGS video board's ROMs, which aren't in the set here |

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
- `docs/machine-checklist.md` and `docs/remaining-machines.md` once it runs software.
- The media tool: the CP/M disk parameters of the machine.

## Order (decided 2026-12-26)

The brief's order was DMV, RC759, MZ-5500, Tandy 2000, A 7150. The Tandy 2000 was written second, because MAME's driver for it
works and all its chips but the CRT9007 were here; the other three are "not working" in MAME and each lacks something that has
to be fetched first.

## To do for the Tandy 2000 after its first build

- `vitrine-cli test-rom tests/roms/tandy2000 --pictures <dir>`: the text, the bars after four key bytes; pin the digests.
- MS-DOS from `t2kdos/t2kdos.td0`: how many frames to the date prompt (`pc_frames_to_dos` in `src/host/typing/loading.cpp`
  has a guess of 900); Lotus 1-2-3 and WordStar for the graphics board and the keys.
- Speed: 1.5 times real time or better in a release build.

## Asked of the main session (2026-12-26)

- `dmv_kbmcu.bin` (MAME device set `dmv_keyboard`, SHA-1 ed09048ef03c602dba17ad6fcfe125c082c9bb17) and
  `dmv_int_8088_32167.bin` (`dmv_k230`, 4f50ef25008851ae6f0c670f19d63f4e61249581) into `tests/data/local/firmware/dmv/`.
- For the MZ-5500: MAME's software list `mz5500_flop`, and Sharp's technical manual (the keyboard's protocol through the
  8255, and the video registers at ports 110 to 15F), which is on manualslib.
- For the A 7150: the KGS K7070's ROMs (MAME's `robotron_k7070` device) and the TOSEC disks.
- For the RC759: nothing yet; Datamuseum's pages are public.
