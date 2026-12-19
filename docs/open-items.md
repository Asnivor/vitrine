# Open items across the cores

Every core's unfinished work, in one place. Each core keeps the detail in its own doc's open items section.
This page names that section, gives the headline items, and lists what lives nowhere else. When an item is
done, strike it in the core's doc, and here too if it is listed. Collected on 2026-12-14, with the six cores added that day;
brought up to date the same evening (tape recording on the Jupiter Ace and ZX81, the Enterprise's and Spectravideo's
disks, the Sharp MZ's floppies).

Requests that aren't tied to one core are in [backlog.md](backlog.md). Questions waiting for the user are in
[open-questions.md](open-questions.md).

## Most wanted

These were found at review and are the most visible gaps:

1. **Enterprise: the key matrix's labels** ([enterprise.md](enterprise.md), Open items 1). Some positions don't do
   what their names say. Found by probing: (7,4) acts as HOLD, (0,7) as a shift, (7,3) types 0, (5,4) deletes.
   Check them against EXOS's key table.
2. **Sorcerer: the Fastgammon tape's CRC error** ([sorcerer.md](sorcerer.md), Open items). The recording is
   MP3-sourced. A band-pass prefilter didn't help. The full-CLOAD test is hidden as `[.sorcerertape]`.
3. **CoCo 3: Lode Runner Beta 4.1 stops after EXEC** ([dragon.md](dragon.md), §6.8).
4. **TI-99/4A: the speech** ([ti99.md](ti99.md), Decisions and open items). It uses TMS5220 coefficients, not the
   TMS5200's. Nobody has listened to it yet.

## Disk systems

Where each core stands on disks (checked against the code, 2026-12-14). Detail is in each core's doc.

| State | Cores |
|---|---|
| **No disk drive at all** | **Nascom** (the Gemini/Lucas controllers and the `.dsk` layout remain). The ZX81's Larken is built; its ZXpand remains. The ZX80 had none worth building |
| **Built, but blocked or partly working** | **Sord M5**: the FD-5 is built (its unpatched ROM on its own Z80; BASIC-F reads and writes FD-5 disks, with write-back and savestates), but no real FD-5 images or CP/M boot disk are local, so CP/M and the unit's own DOS commands are untested. **Colour Genie**: the EG2013 reads single-sided `.cgd` and `.td0` disks (lists, loads and runs games); double-sided `.cgd` images still fail and the WD2793 timing is unverified. **TI-99/4A**: double density works on the SNUG BwG card; the CorComp card is incomplete. **Acorn Atom**: the 8271 reads, but a full `*DOS` session is untried. **Einstein**: the blank-screen games were the I/O decode (fixed: Chuckie Egg and Disco Dan run, write-back tested); a full TOSEC survey remains, and some TOSEC disks have deleted directory entries. **Jupiter Ace** (Deep Thought: formats its own blank `.dti`, DSAVE/CAT/DLOAD and write-back work; no public images to check against). **Sharp MZ** (the MZ-1E05 and MZ-80FD are built and their ROMs boot and write disks they format; no MZ-700 or MZ-80K disk software survives locally; the MZ-1E14 and MZ-800 Quick Disk are next) |
| **High-level only** | **Commodore PET**: the IEEE drives are emulated at the DOS level, not by running their ROMs; sequential and relative files and the command channel are incomplete |
| **Working** | **Mattel Aquarius** (the Quick Disk, 2026-12-14), ZX Spectrum (+3, +D, DISCiPLE, Opus, Beta 128, Didaktik), Amstrad CPC, PCW, SAM Coupé, BBC Micro, Electron, C64, C128, VIC-20, C16/Plus4 (true 1541/1551/1571/1581), Atari 8-bit, Apple II, Dragon/CoCo, Oric, MSX, MTX, TRS-80, Lynx, Exidy Sorcerer (Micropolis CP/M; the video/disk unit's drives are fitted but no image for it is local), **Enterprise** (EXDOS boots IS-DOS), **Spectravideo** (Disk BASIC and CP/M; track 0 is laid down as MFM, not FM), **VTech** (VZ DOS, with write-back), ZX81 (Larken LDOS; no original Larken images, `.lark` defined from the ROM), **Sharp X1** (2D, D88 and HFE, with write-back) , **Sharp MZ-2500** (D88 and Extended DSK, with write-back) |

## Wanted from outside archive.org

After the user's archive.org login opened TOSEC 2025, MAME's software lists and the merged MAME set
(2026-12-14), these were still not found. Everything else the open items need is now local.

- **Aquarius Quick Disk**: original disk images, to try real software (the Quick Disk itself is built and works on a
  disk AQ-DOS formats; see [aquarius.md](aquarius.md)). Martin van der Steenoven's Quick Disk page was saved by hand (2026-12-14).
- **Jupiter Ace, Deep Thought**: real `.dti` disk images (none are public; the core formats its own blank disk
  and round-trips it, see [jupace.md](jupace.md)). Also any Ace speech software for the SP0256 add-on.
- **Sharp MZ floppies**: MZ-80K (MZ-80FD) and MZ-700 (MZ-1E05) disk images. The MZ-1E05 and MZ-1E14 ROMs, MZ-800
  disks (Extended DSK) and Quick Disk images were found; see [mz.md](mz.md).
- **Sord M5 FD-5**: real FD-5 disk images and a CP/M boot disk, to test the FD-5's own DOS and CP/M (the test disk is built in the FD-5's layout; see [m5.md](m5.md)).
- **Electron**: an original Cumana disc, to check its catalogue.
- **Dragon**: Stewart Orchard's tmgtest and VDG/SAM glitch tests (not public).
- **Colour Genie**: the manual's keyboard diagram, or a sharp photograph of the keyboard (the row ends).
- **Photographs** (free licence) of the Aquarius II, Laser 310, MZ-80A, Commodore SX-64, Philips NMS 8245, Sony
  HB-F1XD and HB-F1XV, and a cleaner PET 4032.
- **Measurements** no archive holds: NTSC VIC-II chroma, the Atom Colour Card's palette, the PET's snow, the
  Aquarius's video contention.

## By core

| Core | Where | Headline items |
|---|---|---|
| Amstrad CPC | [amstradcpc.md](amstradcpc.md) §7 | Mostly done; see the section |
| Apple II | [apple2.md](apple2.md) Open items | Blanking and colour phase checks, IIc ports, Mockingboard, mouse, serial cards, printers, ProDOS clocks |
| Atari 8-bit | [atari800.md](atari800.md) §10 | 5200 (open question), Acid800's remaining failures, POKEY phantom keys, the 850 |
| Acorn Atom | [atom.md](atom.md) Open items | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: LOAD stays at PLAY TAPE), Leader-wait acceleration, a full `*DOS` session, the 6522's peripherals, the Colour Card palette |
| BBC Micro | [bbcmicro.md](bbcmicro.md) Still to do | b2's tests, Music 5000 with Ample, FSD files untried |
| C128 | [c128.md](c128.md) Open items | CP/M from a real disk, 1571 burst loads, real TAP loading and cartridge checks, tape loader acceleration, VDC edge cases, BASIC autorun |
| C16 / Plus/4 | [c16.md](c16.md) §10 | V364 speech, SID cartridge, big RAM expansions, the 1551 as device 9, TED light pen, timing tests |
| C64 | [c64.md](c64.md) §9a | NTSC chroma measurements, the remaining **Open:** points in §9a |
| Colour Genie | [cgenie.md](cgenie.md) Open items | The wait states and tape speed, the graphics mode's height, the on-screen keys at the row ends, the joystick keypads' select bit, disks untested with real images |
| Dragon / CoCo | [dragon.md](dragon.md) §10, §6.8 | PAK snapshots, Delta DOS, 3rd/4th drives, CoCo RS-232, the D64's ACIA, cartridge sound, Lode Runner |
| Einstein | [einstein.md](einstein.md) §10 | 80-column card, the 8251 and printer, tape, Ctrl-Break, the remaining game survey, XtalDOS coverage, the AY write log |
| Exelvision EXL 100 / Exeltel | [exl100.md](exl100.md) Open items | Exeltel: the TMS7042 is rebuilt (no real dump), the Exelmemoire/CROS cartridge (the Spanish ROM needs it), paging bits 1-2 (the cartridge page), speech-ROM phrases, modem; joysticks, disks, loader acceleration, K7 write-back, speech survey, more cartridges |
| Electron | [electron.md](electron.md) §10 | Plus 2 and other expansions, the Cumana catalogue, ULA fine timing, survey failures |
| Enterprise | [enterprise.md](enterprise.md) Open items | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: RUN does not print 42), **key labels**, wait states, BASIC with EXDOS, tape recording untested (no IS-BASIC SAVE/LOAD test yet), tape loading/acceleration needs a real recording, more loader media |
| Camputers Lynx | [lynx.md](lynx.md) Open items | Not drawn through `crt_monitor`, the 128K's `TAPE n` speeds, the Scorpion and Danish ROMs' commands untested, the 512 x 480 expansion, printer and UART |
| Sord M5 | [m5.md](m5.md) §10 | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: LOAD answers Err 2), FD-5 built, but no real FD-5 images or CP/M locally (its DOS commands and CP/M untested), 64KBF/64KRX modules, BRNO mod, faster loading, flash loading, printer |
| MSX / MSX2 | [msx.md](msx.md) §10 | More mappers (SCC+), failing cartridges and disks, other disk interfaces, DMK, loader loops, printer |
| Jupiter Ace | [jupace.md](jupace.md) Open items | The Deep Thought interface untested against a real `.dti` dump (its format reader/writer, two-sided order and error flags), the speech board untested with real speech software, the `.ace` register heuristics, a 60 Hz model, the tape recorder motor |
| Commodore CBM-II | [cbm2.md](cbm2.md) Open items | Cartridges and expansion cards, the ACIA's IRQ and receive side, the P500's VIC-II beyond text mode, the on-screen keyboard's rows against a photograph, the drive's DOS commands and write-back, the B-series monitor profile, the r1/b500/German ROM sets |
| VTech CreatiVision / Laser 2001 | [crvision.md](crvision.md) Open items | The Laser tape loads its own recordings only at 107% speed (a timing or polarity fault to find), Laser DOS needs a good disk image (the Kaarme dump's catalogue is empty) and disk writes are unverified, no commercial cassettes, the printer, the RAM expansions |
| Nascom | [nascom.md](nascom.md) Open items | Disks (Gemini/Lucas and `nascom_dsk`), Nas-Sys 3 (NET) needs its network card, TOSEC `.tap` files (a BASIC program in a Spectrum-style TAP block), MAME `.chr` files |
| Tangerine Microtan 65 / Micron | [microtan.md](microtan.md) Open items | ETI Space Invasion model, MPVDU/TANBUG V3B, TANEX extension ROM selection, HRG card, XBUG `.A` tape files, ACIA/keypad interaction |
| Philips P2000T/P2000M | [p2000t.md](p2000t.md) Open items | Joysticks, the printer port, the TOSEC `.rom` cartridge layout, real 80-column P2000T software, a WAV load with acceleration, the BAD-dump P2000M charset, the floppy expansion and CTC channels 0-2 |
| Mattel Aquarius | [aquarius.md](aquarius.md) Open items | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: CLOAD finds the header, then never finishes), Video contention (unknown, none modelled), the printer stub, CP/M untested, the 4K/32K RAM carts and two-sided tapes, the hand controllers' 16 directions from four buttons |
| Memotech MTX | [mtx.md](mtx.md) §10 | Type 07 FDX boot, DMA writes, 8" drives, RS128 serial, Silicon Disc's other drives, CFX/MFX, TMS9918 remap |
| Oric | [oric.md](oric.md) §10 | Telestrat, the Pravetz 8D's Disk II, Oricutron snapshots, slow `.TAP` encoding |
| Amstrad PCW | [pcw.md](pcw.md) Open items | A real 9512 disc, a game from a non-boot disc, LocoScript, printers, DKTronics AY, wait states, the frame layout |
| Commodore PET | [pet.md](pet.md) Open items | 8296 PLA, SuperPET, snow and geometry measurements, more DOS commands, IEEE printers |
| SAM Coupé | [samcoupe.md](samcoupe.md) Status | The S6 accuracy pass, light pen, the S7 peripherals not yet built |
| Sharp MZ | [mz.md](mz.md) Checks and limits | MZ-1E05/MZ-80FD built; no MZ-700/MZ-80K disk software local (MZ-800 BASIC needs MZ-800 hardware), MZ-1E14 Quick Disk and MZ-800 unbuilt, MZ-1E05/80FD hardware timing inferred from their ROMs, MZ-1X03 joystick signalling, Japanese video timing, exact blanking, WAV/CSW captures against real recordings |
| Sharp X1 | [x1.md](x1.md) Limitations | Gall Force's disk error, XZR and turbo Gandhara blank, Galaxian's colours; PCG timing and raster effects, byte-level DMA, the SIO with no peer, CAS playback unverified, D88 FM/HD and joined volumes; the CZ-8BS1 FM board out of scope. The MB8877's sector-search delay is held in the X1 core and belongs in the shared WD1793 |
| Sorcerer | [sorcerer.md](sorcerer.md) Open items | **Tape CRC**, the video/disk unit's own disks (no local image), monitor variants, Word Processor PAC, tape SAVE, mid-line video |
| Spectravideo | [svi.md](svi.md) §10 | SV-806 80-column card, FM track 0 / disk format, ZCPR3 image, printer and RS-232 cards, flash loading |
| TI-99/4A | [ti99.md](ti99.md) Decisions and open items | **Speech coefficients**, DIV timing, GROM READY, FD1771 command details, RPK banks, the CorComp card |
| TRS-80 | [trs80.md](trs80.md) Open items | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: CLOAD never finishes; the three-level output recorded as two), `crt_monitor`, printer and UART, Model 4, lower-case modification |
| Philips VG5000 | [vg5000.md](vg5000.md) Open items | Printer service and setting, EF9345 8x80 and 40-column variable modes and KRC commands |
| VTech Laser / VZ | [vtech.md](vtech.md) Open items | tape SAVE round trip fails (its test is hidden as `[.taperoundtrip]`: CLOAD never finishes), Loader acceleration (the ROM times every pulse) |
| Robotron KC 85 | [kc85.md](kc85.md) Open items | D004 floppy interface (declared, not emulated), D002 sub-bus, loader acceleration, tape recording only in CSW, physical OSK rows unverified against a photo, video border/frame-end rendering, TOSEC software survey |
| VIC-20 | [vic20.md](vic20.md) §10 | VIA CB1 shift modes, Tokra's $9000 test, banked cartridge menus, user port and RS-232, blanking timings |
| ZX80 | [zx80.md](zx80.md) §9 | Loader acceleration, hi-res tricks, ZX Printer, MicroAce, 8K-ROM keyboard, border widths |
| ZX81 | [zx81.md](zx81.md) Open items | ZXpand (Larken LDOS is built; no original Larken images), hi-res modes, ZX Printer, Chroma 81, QS sound, Lambda and other clones |
| ZX Spectrum | [plusd.md](plusd.md), [interface1.md](interface1.md), [ferranti-ula.md](ferranti-ula.md) and the other ZX docs | Each peripheral's doc has its status. ULA snow, gate traces and Membrain are in [ferranti-ula.md](ferranti-ula.md) |

## Not recorded in a core's doc

- **Model pictures still missing** (`ui/models/`, see its README): the Commodore SX-64 (its photographs keep the table), Philips NMS 8245, Sony
  HB-F1XD and HB-F1XV, and the C-BIOS models (no machine of their own); the Philips VG5000 and Casio PV-2000 (no free photograph of the whole
  machine: Commons has close-ups, and a solar-power chart under the PV-2000's name); the Thomson MO5E and TO9 (the TO9.jpg on Commons is a TO9+),
  the Microbee PC85 and 128K, Apogey BK-01, the Pentagon 128, the Philips P2000M, the Exelvision EXL 100 and Exeltel (Commons' EXL 100
  photograph is mostly desk and monitor), the high-profile CBM-II (B128-80HP, CBM 710/720: the one photograph has no known author) and the
  P500, the Sharp X1 turbo models 40 and 10, and the Sharp MZ-1500, MZ-2000 and MZ-2200 (none on Commons). The Aquarius II, Laser 310, MZ-80A, TO8 and MO5 NR use a sister model's photo. The PET 4032 cut-out is rough at the edges. A cleaner photo would
  help, and it stands in for every full-keyboard PET.
