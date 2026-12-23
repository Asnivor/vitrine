# Progress: Tiki 100, alphaTronic PC, 380Z, 480Z

A working file of the branch `cl/z80eu`; it goes when the work is done.

| Machine | State |
|---|---|
| Tiki 100 | Core written; not built yet. To do: look at the picture, disks and LOCK lamp; card, documents, typed loading |
| alphaTronic PC | Core written; not built yet |
| RM 380Z | Core written; not built yet |
| RM 480Z | Core written, without the disk unit; not built yet |
| MUPID II | No software found: not offered so far |

Shared files taken unchanged from other branches: `cores/shared/disk_station.*` and `parallel_printer.h`
(`cl/japanz80`). With additions: `cores/shared/flux_station.*` (`cl/trs80b`, plus `FluxStationSetup::save`) and
`devices/storage/floppy/formats/cpm/` (`cl/cpm`, plus the Tiki's rows).
