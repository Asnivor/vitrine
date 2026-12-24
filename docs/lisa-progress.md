# Lisa: progress

For whoever takes this branch (cl/lisa) up next. Removed when the work is finished. The hardware is in `lisa.md`.

- Written: `src/cores/lisa` (Lisa 2/5, 2/10 and Macintosh XL), and its devices: `devices/cpu/cop400`,
  `devices/storage/hard_disk/profile`, `devices/storage/floppy/controllers/lisa_fdc`. Cards, keyboard colours, bezel,
  shelf, media tool's formats and blanks, notices.
- No build has been made yet; the queue has the branch.
- `tests/data/local/lisa/extracted` holds the software: `sl/lisa/<set>/*.image` (DiskCopy 4.2, 400K, nearly all with
  tags) and `media/` (Office System 1.0 on a ProFile, in BLU's format, twice; five Twiggy disks of 871,424 bytes).
  Still zipped: TOSEC's Xenix and LisaFont as A2R flux.
- When cl/colourmac is merged: `load_mac_disk` reads A2R, so add `a2r` to the floppy slot's types and to the format's
  machines; keep `lisa` in the shelf's `dc42` and `image` rows, which that branch adds with `mac` alone, and keep
  its Macintosh test before or after `is_lisa_boot_disk` (they never both match).
- To be timed on the first run: the typed loading of a floppy (`~N{Command+2}`), for `host/typing/loading.cpp`.
- Next: the boot ROM's tests on each model; the Office System from a ProFile; Workshop, Xenix, MacWorks; the mouse's
  directions; the sound; speed; real tests in `lisa_tests.cpp`; then the Lisa 1's Twiggy drives.
- ROMs: `tests/data/local/firmware/lisa`. Software: `tests/data/local/lisa`.
