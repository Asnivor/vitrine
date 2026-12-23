# Progress: UT-88, Micro-80, Partner 01.01, DVK

Working notes, removed in the last commit. Branch `cl/ussr3`, merged with `merge/night` 2552484 (whose `cpu/i8080` already has
`read_stack` and `write_stack`, used by the quasi-disk).

Paused 2026-12-23 at the user's request, until midnight. Nothing here has been compiled, run or tested yet.

## Done (not built yet)
- Core `ut88`: UT-88, its first module, Micro-80 (two monitors), Radio-99DM, Kristall-2. Tests in `src/cores/ut88/tests`.
- Its registry and CMake entries, shelf names, loading lines, monitor, key colours, firmware rows, notices and `docs/ut88.md`.
- The media tool knows `rku`, `rk8`, `pki` (with its leading E6) and `ramdisk`.

## Next step
Write `src/cores/radio86rk/partner.{h,cpp}`: the Partner 01.01 as its own class on `cores/shared` (MachineBase, Cassette,
DiskStation), made by the Radio-86RK's factory for a new model. The `Radio86Rk` class and its other models stay as they are.
First read how the ROM programs the 8275 (`FF3F` in `radio86_partner_partner.rom`, which is at &E000) for the frame's length,
and the tape reader at `FBA2`.

Then: the first build request (`[ut88],[radio86rk],[media],[shelf],[typing]`), DVK-2 and DVK-3, cards, and `ut88`'s §8.

## The Partner, as found so far
- 18 MHz fits both clocks: CPU and 8253 a ninth (2 MHz), the 8275's characters a twelfth (1.5 MHz).
- Every 2K of the address space goes where the map (&DA00 bits 4 to 7) says. From the D14 PROM (Emu80's copy), each range
  up to the next; "module ROM" and "module RAM" are the selected module's windows, "slot" the I/O at &D800:

| Map | |
|---|---|
| 0 | 0000 ROM 2, 0800 RAM 1, 8000 RAM 2, D800 slot, E000 module ROM, E800 ROM 2 |
| 1 | 0000 RAM 1, 8000 RAM 2, D800 slot, E000 ROM 2 |
| 2 | 0000 RAM 1, 8000 RAM 2, D800 slot, E000 module ROM, E800 ROM 2 |
| 3 | 0000 RAM 1, 8000 RAM 2, D800 slot, E000 module ROM |
| 4 | 0000 RAM 1, 8000 RAM 2, B800 module RAM, C000 RAM 2, D800 slot, E000 module ROM |
| 5 | 0000 RAM 1, 8000 module RAM, C000 RAM 2, D800 slot, E000 module ROM |
| 6 | 0000 RAM 1, 8000 RAM 2, A000 ROM 1, C000 RAM 2, D800 slot, E000 module ROM, E800 ROM 2 |
| 7 | 0000 RAM 2, 8000 RAM 1, D800 slot, E000 module ROM, E800 ROM 2 |
| 8 | 0000 RAM 1, 8000 module ROM, A000 ROM 1, C000 ROM 2, C800 module RAM, D800 slot, E000 module ROM, E800 ROM 2 |
| 9 | 0000 RAM 1, 8000 module ROM, A000 RAM 2, C800 module RAM, D800 slot, E000 module ROM, E800 RAM 2 |
| 10 | 0000 RAM 1, 4000 module ROM, 6000 RAM 1, 8000 module RAM, C000 ROM 2, C800 RAM 2, D800 slot, E000 module ROM, E800 ROM 2 |
| 11 to 13 | nothing |
| 14 | 0000 RAM 2, 7800 module RAM, B800 module ROM, D800 slot, E000 ROM 2 |
| 15 | 0000 RAM 2, 8000 RAM 1, F800 ROM 2 |

- Slot: D800 8275, D900 PPI, DA00 map, DB00 8257, DC00 and DD00 the module's devices, DE00 the module (a low bit: 0 SD card,
  1 floppy disks, 2 colour board). Disks: DC00 WD1793, DD00 bit 3 drive and bit 7 side. Colour board: DC00 bit 7 low turns
  it on, DD00 its 8253.
- 8257 channels: 0 disks, 2 picture, 3 RAM refresh. The 8275's VRTC interrupts as RST 6.
- Its ROMs are in `tests/data/local/firmware/radio86rk` (`radio86_partner_*`) and match MAME's hashes.

## Open questions
- The Micro-80's vertical blanking length isn't in the article; 320 lines are assumed.
- Radio-99DM, Kristall-2 and the first module stay only if real software runs on them.
- Irisha only if software turns up.

## Local data
ROMs in `tests/data/local/firmware/ut88`, media in `tests/data/local/ut88`.
