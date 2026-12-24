# American games computers: progress

Working notes for `cl/usgames`, removed when it is finished. Order: Interact (exists), Astrocade, APF, Compucolor II,
VideoBrain. The brief is `BRIEF-cl-usgames.md` beside the worktrees.

First build b9ace5b: all five machines run; the documents' "Checked with" say what was tried by hand (2026-12-24).
Changed since, and to look at in the next build:
- Astrocade: two waiting interrupts, so that 300 baud tapes load without a `?`; text typed by Vitrine uses the WORDS key.
- APF: `INIT` on a blank disk, `SAVE`, `DIR` and `RUN`; `CLOAD` of the stereo recordings as they are (artist, defender, spacedst,
  zap, missimpa).
- VideoBrain: the picture 27 dots further left; *Tennis* and *Lemonade Stand* whole; SHIFT typed as a lock.
- Compucolor and APF by `--game`: the new typed lines. The three consoles' `.bin` cartridges by `--game`.
- Test ROMs (`tests/roms/{astrocade,apf,compucolor,videobrain,hector}`), tried with a patched copy of the first build: look at
  `vitrine-cli test-rom ... --pictures`, then `--update` for the digests, and commit them.
- Astrocade tapes by `--game` (a `.prg`, a 300 baud and a 2000 baud recording): the shelf puts the right BASIC in and types
  `:INPUT`. An Interact's by `--game`, now with merge/night's script.
Then: the full suite, the debug build, this file removed, the report.
