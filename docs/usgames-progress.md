# American games computers: progress

Working notes for `cl/usgames`, removed when it is finished. Order: Interact (exists), Astrocade, APF, Compucolor II,
VideoBrain. The brief is `BRIEF-cl-usgames.md` beside the worktrees.

- Astrocade: devices, core and tests written; not yet run.
- APF: the MC6800 variant in cpu/m6801, cores/apf (cartridges, BASIC, tape, disk), tests; not yet run. To find out by
  running: how BASIC's INIT, SAVE, RUN and DIR are typed (the disk test guesses). The disk's registers and format are
  read out of the BASIC ROM (68BEh on), and are in formats/apf/README.md.
- Local software: tests/data/local/usgames (MAME's lists) and usgames/tosec (zips).
- Compucolor II, VideoBrain: to do. Interact: model card, shelf word, more titles to run.
