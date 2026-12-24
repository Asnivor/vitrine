# Progress: UT-88, Micro-80, Partner 01.01, DVK

Working notes, removed in the last commit. Branch `cl/ussr3`, merged with `merge/night` 2552484 (whose `cpu/i8080` already has
`read_stack` and `write_stack`, used by the quasi-disk).

Merged with `merge/night` b0ccba6. `src/cores/shared/machine_base.h` is `cl/japan68`'s, unchanged (`end_frame(flags, cycles)`).
Nothing here has been compiled, run or tested yet.

## Done (not built yet)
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
The first build: `[ut88],[radio86rk],[dvk],[kmd],[rx01],[ie15],[k1801vm1],[uknc],[bk],[media],[shelf],[typing],[input],[allcores],[presets]`.
Look at the Partner's picture (the character ROM's bank order is worked out, not seen), its colour tapes and its sound, and at
the DVK-1, 2 and 3. Then `ut88`'s §8.

## Open questions
- `dvk/disks/rt11sj-dx.dsk` is made by a script from the files of the DVK-3's disk; no real DVK-2 disk was found.
- The Micro-80's vertical blanking length isn't in the article; 320 lines are assumed.
- Radio-99DM, Kristall-2 and the first module stay only if real software runs on them.

## Local data
ROMs in `tests/data/local/firmware/ut88`, media in `tests/data/local/ut88`.
