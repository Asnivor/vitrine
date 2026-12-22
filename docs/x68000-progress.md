# X68000 progress log

Branch `cl/x68000`. The design is in [x68000.md](x68000.md). Updated 2026-12-22 13:45.

- [x] Research and `x68000.md` (599688f)
- [x] `devices/sound/ym2151` (ymfm OPM), `msm6258`, `hd63450`, `z8530`, `mb89352`, with tests (a5f710e)
- [x] MFP serial clock (a5f710e); uPD765 at 8 MHz, multi-track, uPD72065 (27ce38e)
- [x] Core boots to the insert-disk screen on X68000, SUPER and XVI (fe185c2)
- [x] Human68k 3.02 prompt on all three; a typed `dir` answers on the X68000 only so far; mouse in Gradius' Visual Shell
- [x] SASI: format, transfer system and boot, on the X68000. SCSI: the same on the SUPER; the XVI boots that disk
- [ ] Fifteen games in play with picture and sound (table below)
- [ ] ADPCM byte rate not yet measured
- [ ] Tests still to write: Human68k with a typed line, mouse, SASI and SCSI in the machine, write-back, six-button pad
- [ ] `[allcores]` and the full suite: not run
- [ ] GUI pictures of keyboard, bezel and card; presets: written, not looked at
- [ ] X68030: undecided, leaning to leave out. MIDI, Mercury Unit: not started
- [ ] Final documents; remove this log

## Games (harness runs, pictures looked at)

- **In play:** Gradius, Final Fight, Chourensha 68K, Dragon Spirit, Bosconian, Arkanoid, Space Harrier, Detana! Twin
  Bee, Image Fight, Xevious, Naious, Ys III, Mad Stalker, Thunder Force II (black at frames 5600 and 7200: to check).
- **Attract mode or demo, not played:** Fantasy Zone, Marchen Maze, Motos.
- **Title, menu or intro only:** Akumajou Dracula, Parodius Da!, Galaga '88, Genocide, Geograph Seal, Etoile Princess,
  Salamander, Daimakaimura, Knight Arms, Phalanx, Street Fighter II, Gradius II, Lagoon, Sol-Feace, Star Cruiser, Asuka
  120%, Marchen Paradise, Ys, Ys II, Cotton (the TOSEC "Disk 2" goes in drive 0).
- **Ask for another disk:** Granada, Thunder Blade; Nemesis '90 Kai (disk 2 isn't local).
- **Fails:** Baraduke, a black screen to frame 8500 although its frame loop runs and its layers and palettes are set.
- **Not tried:** Super Street Bomber X.

## Log

- 13:45 The SUPER's IPL ROM is 1.1: its default SRAM boots the internal SCSI disk, and 1.0's can't. Checked by booting.
  The debugger's bus view shows the DMA controller. Next: Baraduke's contrast and CRTC registers from a saved state.
