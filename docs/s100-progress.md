# Sol-20, Heathkit, Altair and IMSAI: progress

The worker's log for `cl/s100`; it goes when the work is finished. Nothing here has been built yet.

## Done, not built

- Sol-20 (`src/cores/sol20`, [sol20.md](sol20.md)) with its devices: `io/cuts`, `video/vdm1`, `storage/tape/formats/cuts_tape`,
  `storage/program/solos_ent`; `io/im6402` is taken unchanged from `cl/smallmix`.
- Heathkit (`src/cores/heathkit`), first stage: the H88 (MTR-88, two cassette recorders) and the H89 (MTR-89, three H-17
  hard-sector drives), with `terminal/h19`, `storage/floppy/controllers/h17`, `storage/floppy/formats/h8d`,
  `storage/floppy/media/hard_sector_disk`, `storage/tape/formats/h8t`.

- Altair 8800 and IMSAI 8080 (`src/cores/altair`, [altair.md](altair.md)) with `controllers/mits_dcdd`, `controllers/imsai_fif`,
  `formats/mits_dsk`, `formats/imsai_dsk`, `program/intel_hex`. The H19 terminal moved to `src/cores/shared` for it.

- The Heathkit H8 (XCON-8, PAM-8) with its panel, on the same terminal, cassettes and H-17.

- The media tool reads HDOS and CP/M on H8D disks, and CP/M on the IMSAI's (`filesystems/hdos`, `open_cpm_copy`).

- Test ROMs of our own for all three cores (`tests/roms/{sol20,heathkit,altair}`). They have run in a small 8080 simulator in
  Python only; their digests wait for a build (`vitrine-cli test-rom ... --pictures`, look, `--update`).

- merge/night 9f05648 is merged. Its rule that all media start: the disks and programs start themselves
  (`tests/media/starts.txt`), the tapes have scripts (`loading.cpp`). The H8's (LOAD, then GO on the panel) and the H88's
  Go after the load are read out of the monitors' code, and not tried yet.

## Next

1. The first build, and what it shows.
2. Both cores' rows in core-audit.md, once vitrine-cli can say what they have; the documents' status after it.
3. The Z-90's soft-sectored controller (Z37).

## Local media

`tests/data/local/heath8/{disks,tapes}` holds copies, under short names, of images from `s100/heath/sebhc` and
`s100/mame-sl/h88_cass.zip`; the tests use those. `s100/sol20` has the Sol-20's tapes. `s100/{altair,imsai}/disks` and
`s100/altair/programs` hold copies for the Altair's tests, from `s100/web`.
