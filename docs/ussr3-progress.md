# Progress: UT-88, Micro-80, Partner 01.01, DVK

Working notes, removed in the last commit. Branch `cl/ussr3`, merged with `merge/night` 2552484 (whose `cpu/i8080` already has
`read_stack` and `write_stack`, used by the quasi-disk).

Merged with `merge/night` b0ccba6. `src/cores/shared/machine_base.h` is `cl/japan68`'s, unchanged (`end_frame(flags, cycles)`).
First build: 337fa2e (299 passed, 7 failed). The fixes for those seven are in, waiting for the second build.

## Done
- Core `ut88`: UT-88, its first module, Micro-80 (two monitors), Radio-99DM, Kristall-2. Tests in `src/cores/ut88/tests`.
- Its registry and CMake entries, shelf names, loading lines, monitor, key colours, firmware rows, notices and `docs/ut88.md`.
- The media tool knows `rku`, `rk8`, `pki` (with its leading E6), `ramdisk` and `cpm`.
- The Partner 01.01, a model of `radio86rk` (`partner.cpp`, `docs/radio86rk.md` §12), with its tests, shelf and loading lines.

- Core `dvk`: the DVK-3 (`src/cores/dvk`), the KMD (`src/devices/storage/floppy/controllers/kmd`) and RSEL's
  `select_register()` in the 1801VM2; tests `[dvk]`, `[kmd]`; shelf, typing, key colours, monitor, firmware rows, notices.

- Cards: `ut-88` only. Commons has no usable photograph of the other models here or of a DVK.

- The DVK-1 and DVK-2 (`dvk1.cpp`): the MC1201.01, BASIC and FOCAL in ROM, the 15IE terminal from its own ROM with its
  keyboard's PROM, and the RX01 (`src/devices/storage/floppy/controllers/rx01`). The 1801VM1 has two more bits of status for
  its console (shared with the BK, additive). The media tool and the shelf know RX01 disks.
- Left out: the MS 7004's own ROM (its 8035 needs an 8243, which isn't modelled) and the Irisha (no software).

## Next step
The second build, with the same filter and `[tape],[rk_cas],[floppy]`. Then look at the Partner's CP/M (E2), at `--game` on a
real file of each kind, and at the Kristall-2's tapes; then `docs/remaining-machines.md`, the full suite and a debug build.

## Open questions
- `dvk/disks/rt11sj-dx.dsk` is made by a script from the files of the DVK-3's disk; no real DVK-2 disk was found.
- The Micro-80's vertical blanking length isn't in the article; 320 lines are assumed.
- `ZMEJ` on the DVK-3 stays black.

## Local data
ROMs in `tests/data/local/firmware/ut88`, media in `tests/data/local/ut88`.
