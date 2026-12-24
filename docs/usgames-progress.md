# American games computers: progress

Working notes for `cl/usgames`, removed when it is finished. Order: Interact (exists), Astrocade, APF, Compucolor II,
VideoBrain. The brief is `BRIEF-cl-usgames.md` beside the worktrees.

- Astrocade: devices, core and tests written; not yet run.
- APF: the MC6800 variant in cpu/m6801, cores/apf (cartridges, BASIC, tape, disk), tests; not yet run. To find out by
  running: how BASIC's INIT, SAVE, RUN and DIR are typed (the disk test guesses). The disk's registers and format are
  read out of the BASIC ROM (68BEh on), and are in formats/apf/README.md.
- Local software: tests/data/local/usgames (MAME's lists) and usgames/tosec (zips).
- Compucolor II: io/tms5501, video/crt5027, floppy/formats/ccvf, cores/compucolor and tests; not yet run. To check:
  the plot blocks' bit order and the blink bit (from memory, not in MAME).
- VideoBrain: cpu/f8, io/f3853, video/uv201, cores/videobrain and tests; not yet run. To do: how SHIFT is typed.
- Interact: model card, shelf word, more titles to run.
- 2026-12-24: merge/night's merge checked and its fault in loading.cpp repaired; documents of the four cores written; the media
  tool reads Bally `.prg`, APF tapes and the Compucolor's files. Nothing has been built or run yet: that comes first. Then
  look at the pictures, sound, speed, 2000 baud tapes (usgames/astrocade_tapes/unpacked), and write "Checked with" in the
  documents; the final suite and the debug build; remove this file.
