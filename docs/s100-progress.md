# Sol-20, Heathkit, Altair and IMSAI: progress

The worker's log for `cl/s100`; it goes when the work is finished. Nothing here has been built yet.

## Done, not built

- Sol-20 (`src/cores/sol20`, [sol20.md](sol20.md)) with its devices: `io/cuts`, `video/vdm1`, `storage/tape/formats/cuts_tape`,
  `storage/program/solos_ent`; `io/im6402` is taken unchanged from `cl/smallmix`.
- Heathkit (`src/cores/heathkit`), first stage: the H88 (MTR-88, two cassette recorders) and the H89 (MTR-89, three H-17
  hard-sector drives), with `terminal/h19`, `storage/floppy/controllers/h17`, `storage/floppy/formats/h8d`,
  `storage/floppy/media/hard_sector_disk`, `storage/tape/formats/h8t`.

## Next

1. The first build, and what it shows.
2. Both cores' rows in core-audit.md, once vitrine-cli can say what they have; the documents' status after it.
3. The Z-90's soft-sectored controller (Z37), HDOS's files in the media tool.
4. Altair 8800 and IMSAI 8080: a serial terminal, front panels, the 88-DCDD, the FIF.
5. The H8 with its front panel.

## Local media

`tests/data/local/heath8/{disks,tapes}` holds copies, under short names, of images from `s100/heath/sebhc` and
`s100/mame-sl/h88_cass.zip`; the tests use those. `s100/sol20` has the Sol-20's tapes.
