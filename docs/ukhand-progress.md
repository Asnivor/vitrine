# The UK's handhelds: progress

The worker's log for `psion2` and `husky` (branch `cl/ukhand`). Removed when both are done.

- 2026-12-24: both cores written with their devices (HD6303X in `m6801`, HD44780, Datapaks, NSC810, the HD61830's character
  mode), tests, keys, documents, shelf and format rows. Waiting for the first build.

Next, in order: look at every model's picture; a Datapak's start script and a Hunter file's, tried with real files, in
`src/host/typing/loading.cpp` in place of the "open" lines of `tests/media/starts.txt`; bezels; model cards; a test ROM of our
own for each in place of the lines in `tests/roms/missing.txt`.

Media: `tests/data/local/ukhand`. `work/sl1` and `work/sl2` are the first and second Organisers' packs, `husky-software` the
Husky's.
