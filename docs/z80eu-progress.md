# Progress: Tiki 100, alphaTronic PC, 380Z, 480Z

A working file of the branch `cl/z80eu`; it goes when the work is done.

| Machine | State |
|---|---|
| Tiki 100 | Built and looked at (133ea98); test ROM written |
| alphaTronic PC | Built; since then the drives' port, not built yet; test ROM written. To see: the CP/M disk past its banner |
| RM 380Z | Built; since then the recorder's relays and the text's `O`, not built yet; test ROM written |
| RM 480Z | Built; since then the single step, the tape's clock and Shift, not built yet; test ROM written. To see: LOAD |
| MUPID II | No software found: not offered |

After the build: the test ROMs' digests (`test-rom --update`, once the pictures have been looked at), speeds, WAV lengths, and
`@STATUS@` and `@CHECKED@` in the four documents.

Shared files taken unchanged from other branches: `cores/shared/disk_station.*` and `parallel_printer.h`
(`cl/japanz80`). With additions: `cores/shared/flux_station.*` (`cl/trs80b`, plus `FluxStationSetup::save`) and
`devices/storage/floppy/formats/cpm/` (`cl/cpm`, plus the Tiki's rows).
