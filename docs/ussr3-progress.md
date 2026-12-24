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

## Next step
The first build: `[ut88],[radio86rk],[media],[shelf],[typing],[input],[allcores],[presets]`. Look at the Partner's picture (the
character ROM's bank order is worked out, not seen), its colour tapes and its sound.

Then: DVK-2 and DVK-3, cards, and `ut88`'s §8.

## Open questions
- The Micro-80's vertical blanking length isn't in the article; 320 lines are assumed.
- Radio-99DM, Kristall-2 and the first module stay only if real software runs on them.
- Irisha only if software turns up.

## Local data
ROMs in `tests/data/local/firmware/ut88`, media in `tests/data/local/ut88`.
