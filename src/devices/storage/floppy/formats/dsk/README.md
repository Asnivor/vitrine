# DSK and Extended DSK

The CPC's and the +3's disk images (`dsk_format.cpp`; declared in `formats/disk_formats.h`):
- **`.dsk` ("MV - CPC"):** a disk header, then each track's Track-Info block (its sector IDs and FDC status bytes)
  and its sectors.
- **Extended `.dsk` ("EXTENDED"):** the same, with each track's own size and each sector's stored size. Several
  stored copies of a sector mean a weak sector, whose differing bytes become weak cells.
- **Unformatted tracks** (a size of 0 in an Extended DSK's table) have no track, but still count: the disk has
  the cylinders its header declares (`FluxDisk::declare_geometry`, 2026-11-04), so a blank image is a disc
  and a drive holding it is ready, as on hardware. Before, an all-blank image had no cylinders and read as
  no disc.
- A plain DSK can't hold Speedlock's weak sector, so it is recreated from the dump's tell-tales
  (`apply_speedlock_weak_synthesis`).

**Writing (decision 20):** `edsk_from_flux` writes a disk back as an Extended DSK, as the machine left it:
- each track's sectors in the order they pass the head, decoded from the flux;
- their IDs and their data (a weak sector as its several copies);
- their FDC status bytes: CRC errors in the ID or the data, deleted data, missing data fields (an ID with no data after it: status MA, and nothing stored; read back so since 2026-12-23).

What an EDSK can't say (gaps, an unformatted track's noise) is lost, as in any EDSK.

## Where it comes from

Ported from the author's own C# (the reader); the writer is new, after the format's description (CPCEMU's and
the Extended DSK's documents).

## Tests

`src/devices/storage/floppy/tests/floppy_tests.cpp`: a DSK through flux and back to an Extended DSK keeps its
sectors; a blank EDSK is a 40-track disc in a ready drive; the CPC writes a SAVE back as an Extended DSK that catalogues the file
(`src/cores/amstradcpc/tests/cpc_drive_tests.cpp`).
