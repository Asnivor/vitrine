# Open items across the cores

Every core's unfinished work, in one place. Each core keeps the detail in its own doc's open items section.
This page names that section, gives the headline items, and lists what lives nowhere else. When an item is
done, strike it in the core's doc, and here too if it is listed. Collected on 2026-12-14, with the six cores added that day.

Requests that aren't tied to one core are in [backlog.md](backlog.md). Questions waiting for the user are in
[open-questions.md](open-questions.md).

## Most wanted

These were found at review and are the most visible gaps:

1. **Enterprise: EXDOS hangs EXOS's start** ([enterprise.md](enterprise.md), Open items 0). With the EXDOS card
   fitted, EXOS loops at &C4E2-&C4FE waiting on the flag at &BFC0, and the screen stays black. Moving the ROMs to
   MAME's segments didn't help. EXDOS is off by default meanwhile, so disks can't be used yet.
2. **Enterprise: the key matrix's labels** ([enterprise.md](enterprise.md), Open items 00). Some positions don't do
   what their names say. Found by probing: (7,4) acts as HOLD, (0,7) as a shift, (7,3) types 0, (5,4) deletes.
   Check them against EXOS's key table.
3. **Sorcerer: the Fastgammon tape's CRC error** ([sorcerer.md](sorcerer.md), Open items). The recording is
   MP3-sourced. A band-pass prefilter didn't help. The full-CLOAD test is hidden as `[.sorcerertape]`.
4. **CoCo 3: Lode Runner Beta 4.1 stops after EXEC** ([dragon.md](dragon.md), §6.8).
5. **TI-99/4A: the speech** ([ti99.md](ti99.md), Decisions and open items). It uses TMS5220 coefficients, not the
   TMS5200's. Nobody has listened to it yet.

## Disk systems

Where each core stands on disks (checked against the code, 2026-12-14). Detail is in each core's doc.

| State | Cores |
|---|---|
| **No disk drive at all** | **Exidy Sorcerer** (the Exidy video/disk unit), **Sharp MZ** (MZ-80FD, MZ-1E05 and MZ-1E14 with their ROMs in hand, the MZ-800's disks and Quick Disks), **Mattel Aquarius** (the Quick Disk: its AQ-DOS ROM is local, the drive is unemulated by MAME too, and it shares the MZ-800's Mitsumi drive), **Jupiter Ace** (the Deep Thought interface: ROM, boot patch, schematic and format all in hand), **ZX81** (Larken: ROM and manual in hand; ZXpand). The ZX80 had none worth building |
| **Built, but blocked or partly working** | **Sord M5**: the FD-5 is built (unpatched ROM on its own Z80, BASIC-F reads/writes FD-5-format disks, write-back and savestates), but no real FD-5 images or CP/M image/boot cartridge are local, so CP/M boot and the unit's own DOS commands beyond BASIC-F are untested. **Enterprise**: EXDOS hangs EXOS's start, so it is off by default. **Spectravideo**: the SV-801 controller is built, but there is no Disk BASIC or CP/M firmware to boot. **Colour Genie**: the EG2013 is built but untested with a real disk (none in TOSEC). **TI-99/4A**: single density only. **VTech**: reads only, no write-back. **Acorn Atom**: the 8271 reads, but a full `*DOS` session is untried. **Einstein**: several TOSEC games stay on a blank screen; write-back untested |
| **High-level only** | **Commodore PET**: the IEEE drives are emulated at the DOS level, not by running their ROMs; sequential and relative files and the command channel are incomplete |
| **Working** | ZX Spectrum (+3, +D, DISCiPLE, Opus, Beta 128, Didaktik), Amstrad CPC, PCW, SAM Coupé, BBC Micro, Electron, C64, C128, VIC-20, C16/Plus4 (true 1541/1551/1571/1581), Atari 8-bit, Apple II, Dragon/CoCo, Oric, MSX, MTX, TRS-80, Lynx |

## Wanted from outside archive.org

After the user's archive.org login opened TOSEC 2025, MAME's software lists and the merged MAME set
(2026-12-14), these were still not found. Everything else the open items need is now local.

- **Aquarius Quick Disk**: disk images, though none are public and a blank `.qd` (FlashFloppy's, local) lets AQ-DOS
  format its own, so this no longer blocks the work. The AQ-DOS ROM was found in MAME's `aquarius_cart` list; see
  [aquarius.md](aquarius.md). Martin van der Steenoven's Quick Disk page was saved by hand (2026-12-14).
- **Jupiter Ace, Deep Thought**: `.dti` disk images (none are public; the hardware, DOS, boot ROM patch and
  format are now documented locally, see [jupace.md](jupace.md)). Also any Ace speech software for the SP0256
  add-on.
- **Sharp MZ floppies**: MZ-80K (MZ-80FD) and MZ-700 (MZ-1E05) disk images. The MZ-1E05 and MZ-1E14 ROMs, MZ-800
  disks (Extended DSK) and Quick Disk images were found; see [mz.md](mz.md).
- **ZX81 disks**: Larken disk images (its ROM and manual were found; see [zx81.md](zx81.md)).
- **Sord M5 FD-5**: real FD-5 disk images and a CP/M image/boot cartridge, to test the FD-5's own DOS and CP/M boot; the test disk is built in the FD-5's layout (see [m5.md](m5.md)).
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
| Atari 8-bit | [atari800.md](atari800.md) §10 | 5200 (open question), Acid800's remaining failures, POKEY phantom keys, tape SAVE, the 850 |
| Acorn Atom | [atom.md](atom.md) Open items | Leader-wait acceleration, a full `*DOS` session, the 6522's peripherals, the Colour Card palette, `.atm` autorun |
| BBC Micro | [bbcmicro.md](bbcmicro.md) Still to do | b2's tests, Music 5000 with Ample, FSD files untried |
| C128 | [c128.md](c128.md) Open items | CP/M from a real disk, 1571 burst loads, TAP and cartridge checks, VDC edge cases, BASIC autorun |
| C16 / Plus/4 | [c16.md](c16.md) §10 | V364 speech, SID cartridge, big RAM expansions, the 1551 as device 9, TED light pen, timing tests |
| C64 | [c64.md](c64.md) §9a | NTSC chroma measurements, the remaining **Open:** points in §9a |
| Colour Genie | [cgenie.md](cgenie.md) Open items | The wait states and tape speed, the graphics mode's height, the on-screen keys at the row ends, the joystick keypads' select bit, disks untested with real images |
| Dragon / CoCo | [dragon.md](dragon.md) §10, §6.8 | PAK snapshots, Delta DOS, 3rd/4th drives, CoCo RS-232, the D64's ACIA, cartridge sound, Lode Runner |
| Einstein | [einstein.md](einstein.md) §10 | 80-column card, the 8251 and printer, tape, games on blank screens, write-back untested, bezel |
| Electron | [electron.md](electron.md) §10 | Plus 2 and other expansions, the Cumana catalogue, ULA fine timing, survey failures |
| Enterprise | [enterprise.md](enterprise.md) Open items | **EXDOS hang**, **key labels**, wait states, extension ROM pages, tape acceleration, more loader media |
| Camputers Lynx | [lynx.md](lynx.md) Open items | Not drawn through `crt_monitor`, the 128K's `TAPE n` speeds, the Scorpion and Danish ROMs' commands untested, the 512 x 480 expansion, printer and UART |
| Sord M5 | [m5.md](m5.md) §10 | FD-5 built, but no real FD-5 images or CP/M local (FD-5 DOS commands and CP/M boot untested), 64KBF/64KRX modules, BRNO mod, faster loading, flash loading, printer, tape write-back |
| MSX / MSX2 | [msx.md](msx.md) §10 | More mappers (SCC+), failing cartridges and disks, other disk interfaces, DMK, loader loops, printer |
| Jupiter Ace | [jupace.md](jupace.md) Open items | **No disks** (Deep Thought interface), the speech board untested with real speech software, the `.ace` register heuristics, the CLI PNG dump not applying `rows_per_line`, tape recording, the digit keys' graphics legends |
| Mattel Aquarius | [aquarius.md](aquarius.md) Open items | **No disks**, video contention (unknown, none modelled), the printer stub, CP/M untested, the 4K/32K RAM carts and two-sided tapes, the hand controllers' 16 directions from four buttons |
| Memotech MTX | [mtx.md](mtx.md) §10 | Type 07 FDX boot, DMA writes, 8" drives, RS128 serial, Silicon Disc's other drives, CFX/MFX, TMS9918 remap |
| Oric | [oric.md](oric.md) §10 | Telestrat, the Pravetz 8D's Disk II, Oricutron snapshots, slow `.TAP` encoding |
| Amstrad PCW | [pcw.md](pcw.md) Open items | A real 9512 disc, a game from a non-boot disc, cursor-pad legends, LocoScript, printers, DKTronics AY, wait states |
| Commodore PET | [pet.md](pet.md) Open items | 8296 PLA, SuperPET, snow and geometry measurements, more DOS commands, tape recording, IEEE printers |
| SAM Coupé | [samcoupe.md](samcoupe.md) Status | The S6 accuracy pass, light pen, the S7 peripherals not yet built |
| Sharp MZ | [mz.md](mz.md) Checks and limits | **No disks** (MZ-80FD, MZ-1E05, Quick Disk), the MZ-800, the MZ-1X03 joystick's signalling, Japanese video timing, exact blanking, WAV/CSW captures against real recordings |
| Sorcerer | [sorcerer.md](sorcerer.md) Open items | **Tape CRC**, **no disks** (the disk unit), monitor variants, Word Processor PAC, tape SAVE, mid-line video |
| Spectravideo | [svi.md](svi.md) §10 | SV-806 80-column card, disk software (no firmware locally), printer and RS-232 cards, CAPS lamp, flash loading |
| TI-99/4A | [ti99.md](ti99.md) Decisions and open items | **Speech coefficients**, DIV timing, GROM READY, FD1771 command details, RPK banks, double density |
| TRS-80 | [trs80.md](trs80.md) Open items | `crt_monitor`, the Model III date prompt in tests, printer and UART, Model 4, lower-case modification |
| VTech Laser / VZ | [vtech.md](vtech.md) Open items | Loader acceleration (the ROM times every pulse), disk write-back |
| VIC-20 | [vic20.md](vic20.md) §10 | VIA CB1 shift modes, Tokra's $9000 test, banked cartridge menus, user port and RS-232, blanking timings |
| ZX80 | [zx80.md](zx80.md) §9 | Loader acceleration, hi-res tricks, ZX Printer, MicroAce, 8K-ROM keyboard, border widths |
| ZX81 | [zx81.md](zx81.md) Open items | **No disks** (Larken, ZXpand), hi-res modes, ZX Printer, Chroma 81, QS sound, Lambda and other clones, cassette recording |
| ZX Spectrum | [plusd.md](plusd.md), [interface1.md](interface1.md), [ferranti-ula.md](ferranti-ula.md) and the other ZX docs | Each peripheral's doc has its status. ULA snow, gate traces and Membrain are in [ferranti-ula.md](ferranti-ula.md) |

## Not recorded in a core's doc

- **The CLI's PNG dump** (`vitrine-cli run --dump`) writes two rows for each scanline for every core drawn
  through `crt_monitor`, because `src/host/avdump` ignores `VideoView::rows_per_line`. The GUI and the ffmpeg
  dumps are right; the PNGs are squashed. Found by the Jupiter Ace worker.
- **Model pictures still missing** (`ui/models/`, see its README): the Commodore SX-64, Philips NMS 8245, Sony
  HB-F1XD and HB-F1XV, and the C-BIOS models; the Aquarius II, Laser 310 and MZ-80A use a sister model's photo. The PET 4032 cut-out is rough at the edges. A cleaner photo would
  help, and it stands in for every full-keyboard PET.
