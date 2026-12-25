# The Commodore 65: progress

For a fresh agent. Remove at the end (its row in docs/README.md too).

- Brief: `G:\Repos\vitrine-wt\BRIEF-cl-c65.md`. Tree `w-c65`, branch `cl/c65`. Builds through main only.
- Written: the devices `cpu/csg4510`, `video/vic3`, `io/f018`, `io/uart4510`, `storage/floppy/controllers/f011`, each with
  tests; the core `src/cores/c65`; its places in the registry, shelf, loading, OSK theme, monitor and media lists.
- ROMs are in `tests/data/local/firmware/c65/c65-<version>.rom`.
- Test disks: `tests/data/local/c65/*.d81`, made from TOSEC's loose files (types guessed: PRG), and MAME's demo.
- Card, firmware rows, README rows done. Build 1 asked for at bebade6.
- Merged merge/night b0ccba6 (888bce9). docs/c65.md, the device READMEs' rows, the notice for the card, the media tool's formats and its
  BASIC 10 listing written since.
- Merged merge/night 8976d9b (8fa6209), every file that both sides changed compared line by line. The F011 and the VIC-III got a power_on().
- Merged merge/night b6ad24c (dd082fc). `tests/roms/c65`, our own test ROM, written; it has run only in a scratch simulator. After a
  build: look at its pictures, then `--update`.
- Merged merge/night 9f05648. Lines in tests/media/starts.txt; the serial drive's script. Neither they nor any build tried yet.
- To do: the first build's faults; pictures and software (every ROM, the demos, C64 games in C64 mode), sound, speed;
  docs/c65.md's Status; GUI screenshots of the keyboard; suite and debug builds; report.
