# X68000 progress log

Branch `cl/x68000`. The design is in [x68000.md](x68000.md). Updated 2026-12-22 14:45.

- [x] Research and `x68000.md` (599688f)
- [x] `devices/sound/ym2151` (ymfm OPM), `msm6258`, `hd63450`, `z8530`, `mb89352`, with tests (a5f710e)
- [x] MFP serial clock (a5f710e); uPD765 at 8 MHz, multi-track, uPD72065 (27ce38e)
- [x] Core boots to the insert-disk screen, and Human68k 3.02 to its prompt, on X68000, SUPER, XVI and X68030
- [x] X68030 (4123114): `rom30.dat` + `iplrom30.dat`, 68EC030, the waits of the book's p. 135. No fault that makes it
  not worth offering has been found; games on it are still to be tried
- [x] Twenty-four games in play with the right picture (below)
- [x] ADPCM: Final Fight takes 7.1 to 9.6 KB/s while a sample plays, by an estimate from the DMA's counter (15.6 kHz is 7.8)
- [ ] Tests: written (disks, mouse, joystick, Human68k, SASI and SCSI, raster interrupts); `[x68000]` to be seen passing
- [ ] Street Fighter II: the tub's front is missing in some frames. Cause: the raster match was only looked at as a line
  starts, so two rasters in a row gave one interrupt. Fixed in `Video::write_crtc`; the picture is to be looked at again
- [ ] Games on the XVI and X68030
- [ ] `[allcores]` and the full suite: not run
- [ ] GUI pictures of keyboard, bezel and card; presets: written, not looked at
- [ ] MIDI, Mercury Unit: not started, optional
- [ ] Final documents; remove this log. For the X68030, `x68000.md` has to say: where rom30.dat came from (read by an
  owner from an X68030 and an X68030 Compact in 2012, nfggames.com forum topic 4900, less 1,024 bytes of E5h padding),
  that `scsiinrom.dat` isn't a dump, and what is approximate (instruction times from Moira's tables, no refresh, 4 KB
  RAM row assumed, averages for the chips' waits, chips and VRAM taken as uncached)

## Games (harness runs, pictures looked at)

- **In play:** Gradius, Gradius II, Final Fight, Chourensha 68K, Dragon Spirit, Bosconian, Arkanoid, Space Harrier,
  Detana! Twin Bee, Image Fight, Xevious, Naious, Ys, Ys II, Ys III, Marchen Paradise, Mad Stalker, Parodius Da!,
  Galaga '88, Geograph Seal, Etoile Princess, Daimakaimura, Granada, Thunder Force II, Thunder Blade, Street Fighter II.
- **Attract mode or demo:** Fantasy Zone, Marchen Maze, Motos, Baraduke, Salamander, Akumajou Dracula, Cotton.
- **Title, menu or intro only:** Genocide (long briefing), Knight Arms, Phalanx, Lagoon, Sol-Feace, Star Cruiser, Asuka 120%.
- **Can't be tried:** Nemesis '90 Kai (disk 2 isn't local), Super Street Bomber X (its disk doesn't start by itself).
