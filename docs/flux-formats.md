<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Flux images in every core with a floppy drive

SCP, HFE and KryoFlux "raw" dumps keep a disk's tracks as they are, copy protection included. The first cores took them
(ZX Spectrum, Amstrad CPC, Oric) and most later ones didn't, or took only some. The user found this with the X68000 on
27 December 2026 and asked for a survey of all the cores and a plan to add the formats to each. This is both.

## What a core needs

1. **Its slot lists the extensions**, or the media pane never offers the files: `devices::with_flux_extensions({...})`
   adds `hfe mfm scp mfi raw hxcstream ipf ctr` to the machine's own (`formats/flux/flux_tools.h`). The machine's own come
   first, as some slots save in the first one's format.
2. **Its loader reads them**: `devices::is_flux_image()` and `devices::load_disk_image()`, before anything that goes by
   the file's size.
3. **It joins a dump's files**: a KryoFlux dump is a file for each track and side. `MediaBay::merge_files` returns
   `devices::merge_flux_streams(files)` for its floppy slots. A zip of them, or one of them opened from its folder, is
   then one disk. TOSEC's names, which end in the two digits and the side, are taken too ("Game (Disk 1)07.1.raw").
4. **It saves a changed one as an HFE**: `devices::written_capture()` does so for a disk that came from such a file
   (`FluxDisk::captured`), and `write_disk_image()` asks it first. A format of sectors would drop the protection, and
   say nothing.

The shared drive classes (`FluxStation`, `DiskStation`, `Upd765Station`, `Vp128Station`, `PcDriveSlot`, `LuxorDrives`
and `CpmMachine`) do all four, so a core that uses one has the formats without a line of its own.

## What was wrong in the decoder

- **High density came out as garbage.** The data separator started from a 2 us cell and stayed within 15 % of it, so an
  SCP or a KryoFlux dump of a 1.2 or 1.44 MB disk, or of an 8-inch one, could never be read, even by the cores that
  listed SCP (PC-98, PC-88VA, FM Towns, IBM PC). `nominal_cell_time()` now tells 2, 1.2 and 1 us apart by the intervals.
- **Worn disks lost sectors.** Each interval was rounded by itself. A transition that comes late makes one interval long
  and the next short, so part of the error is now carried over. Jane (X68000, SCP) went from 1,189 good sectors and 43
  bad to 1,232 and none.
- **An HFE that we wrote called every disk high density** in its header. Vitrine doesn't look at that; a Gotek may.

- **Half of some KryoFlux dumps was refused.** A stream can begin with the index's own block, when the disk was at its
  index as the dump started. That side of the disk came out empty (Frontier: 720 sectors of 1,440).
- **HFE version 3 was refused.** It is read now, with its cells' own times, its index and its noise. A changed one is
  saved beside it, not over it, as what Vitrine writes is version 1 and hasn't room for the times.
- **KryoFlux and HxC streams kept only one revolution.** They now compare all index-bounded revolutions, keep the one
  with the most clean sectors and mark bytes in bad sectors weak where their revolutions differ.

## The cores

Where they stand on 27 December 2026. "Real dump" is a disk from the user's collection that was started.

| Group | Cores | State |
|---|---|---|
| X68000 | x68000 | Done. Real dumps: Atomic Runner Chelnov (HFE, SCP), Jane (HFE, SCP), Genocide 2 (HFE), Detana!! TwinBee (raw) |
| Had them all | zxspectrum, amstradcpc, oric, qx10 | Done; the Spectrum's +D, Opus and Didaktik slots now list raw as well |
| Listed SCP and HFE only | archimedes, riscpc, atarist, atari030, falcon030, bbcmicro, electron, pcw, dragon, dragonbeta, sorcerer (video disks), x1, ql, m20, ibmpc, pc98, pc88va, fmtowns | Done |
| Through the shared classes | the CP/M machines (ampro, attache, bondwell, dmv, idpartner, kaypro, osborne, pcw16, rc702, v1050, xerox820, zorba); the PC-like ones (apricot, compis, mbc55x, mindset, nimbus, octopus, poisk, rainbow, tandy2000, yes, z100); a5105, abc80, abc800, abc1600, alphatronic, applix, bk, bml3, concept, dim68k, excalibur64, fm11, fp1100, iq151, juku, kc87, korvet, max80, nabu, nc100, newbrain, orion128, partner, pasopia, pk8000, poly1, pyldin, rm380z, sage2, smc777, specialist, sprinter, swtpc, tiki100, trs80m2, tsconf, uknc, vector06 | Done |
| Had none | acornsys, adam, amiga, apf, atom, cgenie, comx35, einstein, enterprise, fm7, lynx, m5, microbee, msx, mtx, mz, mz2500, pc6001, pc88, samcoupe, sc3000 (SF-7000), trs80, tvc | Done |
| The last of them | thomson, ti99, ti998, geneve, hector, cortex, svi, and the 1581 and its kin in c64, c65 and mega65; dvk, px4 and px8 have them through the shared classes | Done |
| Don't apply | Commodore's GCR drives (G64, P64, NIB), Apple's (WOZ, A2R, NIB), Atari's 8-bit (ATX), Agat, Compucolor, VTech, Jupiter Ace, ZX81, Victor 9000, Lisa's Twiggy, and the hard-sectored ones (Altair, Horizon, Heathkit, Sorcerer's own) | Their drives don't write IBM's FM or MFM: another decoder, and most have a flux format of their own |

## Stages

1. **The decoder, the shared helpers and the X68000.** Done.
2. **Every other core whose drives write IBM's FM or MFM.** Done.
3. **Real dumps**, from the user's collection. Done: the table is below. A machine with none there has its ordinary
   disks only.
4. **The ones that keep sectors beside the flux.** Done. The Thomson's THMFC1 took its bytes at every 16th cell from
   the index, where Vitrine's own tracks have them; it finds them from the sync marks now, as they fall anywhere on a
   real disk, and the sectors it writes go into the tracks when the disk is saved. The SVI's controller is the model
   that follows the disk's cells, in both densities and at the disk's speed.
5. **What the survey found open besides** is done: FM and Amiga tracks take their best revolution too, KryoFlux and HxC
   streams compare theirs for weak bytes, a 40-track disk dumped in an 80-track drive keeps every second cylinder, and the
   Apple II reads Applesauce's captures (A2R). An HFE can't hold a 2.88 MB disk: a track's length, both sides together, is
   a number of 16 bits in it, and such a track has 100,000 bytes of cells. The collection's `.dfi` files for the C64
   aren't DiscFerret dumps: they are DreamLoad's archives of files.

## Real dumps

Each was started from the media slot, as a user would. Sectors are the MFM ones, good and bad.

| Machine | Disk | Format | Sectors | What comes up |
|---|---|---|---|---|
| ABC 800 | Sockenliv i äldre tid | raw | 2,560 / 2 | its menu |
| Atari ST | Shadow of the Beast II | HFE v3 | 1,589 / 0 | the introduction |
| Atari ST | Mad Professor Mariarti | raw | 799 / 0 | black after 50 seconds, with the drive at work: not looked into |
| Atari ST | Fireblaster | SCP | 797 / 1 | the desktop, as it doesn't start by itself |
| FM-7 | The Cockpit | HFE, SCP | 1,280 / 0 | its menu, the same from both |
| FM77AV | Chikyuu Senshi Rayieza | raw | 2,228 / 374 | Disk BASIC's first question; the bad ones are the protection's |
| IBM PC | Frontier, Jetfighter | raw | 1,440 / 0 | not system disks |
| MSX2 | Reviver | HFE, SCP | 1,439 / 1 | its message about the memory, the same from both |
| PC-8801 | WerDragon | HFE, SCP | 406 / 7 | asks for disk B, the same from both |
| PC-88VA | Tetris | raw | 1,232 / 3 | the title |
| PC-9801 | Legend of Kyrandia | raw | 1,225 / 7 | MS-DOS and the game, which wants another graphics chip |
| PC-9801 | Princess Maker | HxC stream | 1,232 / 0 | asks for disk B |
| PC-9801 | Panic Dolls | HFE, SCP | 1,232 / 0 | "No system files", the same from both |
| SMC-777 | Yakyuu-Kyou | raw | 252 / 13 | its menu |
| X1 | Nocturne | HFE, SCP | 1,280 / 0 | the title, the same from both |
| X68000 | Detana!! TwinBee | raw | 1,224 / 26 | the game's first screen |
| X68000 | Atomic Runner Chelnov, Jane, Genocide 2 | HFE, SCP | 1,232 / 0 to 2 | the games |

## Tests

`devices/storage/floppy/tests/flux_format_tests.cpp` ("[flux]"): the three cell lengths, the files' names, joining. The
X68000's "[flux]" test starts the images in `tests/data/local/x68000/flux`.
