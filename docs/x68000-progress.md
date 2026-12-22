# X68000 progress log

Branch `cl/x68000`. The design is in [x68000.md](x68000.md). Updated 2026-12-22 14:00.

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
- [ ] X68030: to be added after the items above (the user asked). ROM: `rom30.dat` (5d33b5da, FC0000-FDFFFF) then
  `iplrom30.dat`; never `scsiinrom.dat`, which XM6 made from FORMAT.X. rom30.dat was read from an X68030 and an X68030
  Compact by their owner in 2012 (nfggames.com forum, topic 4900), less 1,024 bytes of E5h padding. FC0000-FC01FF is
  the SCSI header, its vectors in the IPL ROM (FF935A, FF9340); Human68k 2.15 is at FC0200, FLOAT about FCE000, the
  debugger about FD3800. Moira's 68EC030 with its caches, the waits of X68030 Inside/Out p. 135; the document says what
  is approximate. A fault that makes it not worth offering goes to "main" with the evidence. Needs its launcher card
- [ ] MIDI, Mercury Unit: not started
- [ ] Final documents; remove this log

## Games (harness runs, pictures looked at)

- **In play:** Gradius, Final Fight, Chourensha 68K, Dragon Spirit, Bosconian, Arkanoid, Space Harrier, Detana! Twin
  Bee, Image Fight, Xevious, Naious, Ys, Ys II, Ys III, Marchen Paradise, Mad Stalker, Thunder Force II (black at frames 5600 and 7200: to check).
- **Attract mode or demo, not played:** Fantasy Zone, Marchen Maze, Motos, Baraduke.
- **Title, menu or intro only:** Akumajou Dracula, Parodius Da!, Galaga '88, Genocide, Geograph Seal, Etoile Princess,
  Salamander, Daimakaimura, Knight Arms, Phalanx, Street Fighter II, Gradius II, Lagoon, Sol-Feace, Star Cruiser, Asuka
  120%, Cotton (the TOSEC "Disk 2" goes in drive 0).
- **Ask for another disk:** Granada, Thunder Blade; Nemesis '90 Kai (disk 2 isn't local).
- **Not tried:** Super Street Bomber X.

## Log

- 13:50 Baraduke fixed: HRL (E8E007 bit 1) reads back; without it the game's read-modify-write gave a 41 kHz line.
  Machine tests for disks, mouse, joystick, pad and Human68k written; first run under way.
- 13:45 The SUPER's IPL ROM is 1.1: its default SRAM boots the internal SCSI disk, and 1.0's can't. Checked by booting.
  The debugger's bus view shows the DMA controller. Next: Baraduke's contrast and CRTC registers from a saved state.
