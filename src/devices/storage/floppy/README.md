# Floppy

Floppy disks as the drive head sees them, the drives, and the controllers of the Spectrum +3
(uPD765A) and the Beta Disk interface (WD1793). The CPC will share all of it.

| Folder | What | Origin |
|---|---|---|
| `media/` | `FluxDisk` (tracks of MFM cells, written tracks kept apart for savestates), `MfmTrack`, the MFM writer/reader, CRC-16, the weak-bit RNG; `mfm_format`: the IBM System-34 track layout, building tracks and decoding their sectors | BizHawk `Floppy/FluxDisk.cs`, `MfmTrack.cs`, `MfmTrackReader.cs`, `Crc16Ccitt.cs`, `WeakBitRng.cs`, `Converters/StandardMfmFormat.cs` |
| `drives/` | `FloppyDrive` and profiles: EME-150/156 (the 3" drives), a 3.5" drive | BizHawk `Floppy/FloppyDrive.cs`, `Floppy/Drives/` |
| `controllers/upd765/` | the uPD765A | BizHawk `Floppy/Controllers/Upd765Fdc.cs` |
| `controllers/wd1793/` | the WD1793 | BizHawk `Floppy/Controllers/Wd1793Fdc.cs` |
| `formats/dsk/` | `.dsk` and extended `.dsk`, with Speedlock's weak sector recreated from a plain dump | BizHawk `Floppy/Converters/CpcDskConverter.cs`, `DiskProtection.cs` (Speedlock) |
| `formats/sector_formats.cpp` | raw sector images, TR-DOS `.trd` and `.scl`, `.udi`, `.fdi`, and `load_disk_image` | BizHawk `Floppy/Converters/` (Raw, Trd, Scl, Udi, Fdi), `DiskImageLoader.cs` |

All MIT (BizHawk team); changes GPL-3.0-or-later.

The disk is modelled at the level of MFM cells, so weak bits, missing or corrupt address marks,
deleted data marks, odd sector sizes and CRC errors behave as on hardware. The uPD765 times
everything that software can observe: seeks against the step rate and the drive's mechanics,
head load, the wait for a sector to come round, bytes at the data rate, overrun, and the result
phase. Its behaviour follows Kevin Thacker's FDC test suites on a real 6128 and Arnold, as the
comments say.

Savestates hold the controller and drive state and the tracks the machine has written, not the
image.

Differences from BizHawk: a scan in progress (uPD765) and a write or format in progress (WD1793)
are saved too.

Not yet ported: the flux-level preservation formats (IPF, SCP, KryoFlux, HFE, CT Raw), and the
copy-protection detector (`DiskProtection.cs`), apart from Speedlock, which the DSK reader needs.

## Tests (`tests/`)

MFM round trips, weak sectors, DSK/TRD/SCL conversion, and the uPD765 and WD1793 driven as a
polling host drives them: seek, read ID, read, write, format, a missing sector, and a savestate in
the middle of a multi-sector read. `[local]` loads every image in `tests/data/local/disks/` (not
committed).
