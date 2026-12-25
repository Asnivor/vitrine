# Hungary, Yugoslavia and Romania: progress

For whoever goes on with the branch `cl/eastb`. Removed when it is done.

| Machine | State |
|---|---|
| HomeLab 2, 3, 4, BraiLab 4 | core, device, tapes, test ROMs, documents written; not built |
| Orao 102, 103 | the same, with its card |
| Galeb | left out: no software was found (not in TOSEC, MAME's software lists or on public pages) |
| CoBra | left out for now: it goes into the Spectrum core |

To do after the first build:
1. Look at the test ROMs' pictures, then write their digests (`vitrine-cli test-rom ... --update`).
2. Run the real ROMs: boot, `PRINT 6*7`, a tape in both speeds, saving and reading back, speech.
3. Try the loading scripts of `src/host/typing/loading.cpp` with real files: a HomeLab BASIC game, one with `[CALL $...]`, an Orao
   BASIC game (Pac-Man), an Orao memory game (Boulder Dash) and those whose memory isn't at 0200h (Sokoban, Figure Chess); what the Orao
   102 can load.
4. Speed of each model, sound's length, the GUI's pages, the full suite, the debug build.
5. Status sections of `homelab.md` and `orao.md`; `remaining-machines.md`; remove this file.
