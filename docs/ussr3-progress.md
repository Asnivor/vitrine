# Progress: UT-88, Micro-80, Partner 01.01, DVK

Working notes, removed in the last commit. Branch `cl/ussr3`, merged with `merge/night` 2552484 (whose `cpu/i8080` already has
`read_stack` and `write_stack`, used by the quasi-disk).

## Done (not built yet)
- Core `ut88`: UT-88, its first module, Micro-80 (two monitors), Radio-99DM, Kristall-2. Tests in `src/cores/ut88/tests`.
- Registry and CMake entries; the media tool knows `rku`, `rk8`, `pki` (with its leading E6) and `ramdisk`.

## Next
1. `ut88`: monitors and bezels, key sizes, theme, shelf, loading lines, documents, notices, cards.
2. Partner 01.01 in `radio86rk` (its own class; the other models unchanged), then the first build request.
3. DVK-2 and DVK-3. Irisha only if software turns up.

## Open questions
- The Micro-80's vertical blanking length isn't in the article; 320 lines are assumed.
- Radio-99DM, Kristall-2 and the first module stay only if real software runs on them.

## Local data
ROMs in `tests/data/local/firmware/ut88`, media in `tests/data/local/ut88`.
