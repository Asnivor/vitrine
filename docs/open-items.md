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
2. ~~**Sorcerer: the Fastgammon tape's CRC error** ([sorcerer.md](sorcerer.md), Open items). The recording is
   MP3-sourced. A band-pass prefilter didn't help. The full-CLOAD test is hidden as `[.sorcerertape]`.~~
   **Done 2026-12-21:** the recording is good; the decoder expected MAME's bit-aligned 8/16-tick halves, not the
   Sorcerer's phase-continuous FSK. Both copies decode identically with all block checksums, and the core now
   recovers the bit clock with a cell-mean PLL.
3. **CoCo 3: Lode Runner Beta 4.1 stops after EXEC** ([dragon.md](dragon.md), §6.8).
4. ~~**TI-99/4A: the speech** ([ti99.md](ti99.md), Decisions and open items). It uses TMS5220 coefficients, not the
   TMS5200's. Nobody has listened to it yet.~~ Fixed 2026-12-21: the shared speech device gained a TMS5200/CD2501E
   variant with MAME's `tms5110r.hxx` pitch and K tables, and the TI-99 uses it; Parsec's speech produces
   non-silent audio of about 2 s. Nobody has listened to it yet.

## Disk systems

Where each core stands on disks (checked against the code, 2026-12-14). Detail is in each core's doc.

| State | Cores |
|---|---|
| **No disk drive at all** | **Nascom** (the Gemini/Lucas controllers and the `.dsk` layout remain). The ZX81's Larken is built; its ZXpand remains. The ZX80 had none worth building |
| **Built, but blocked or partly working** | **Sord M5**: the FD-5 is built (its unpatched ROM on its own Z80; BASIC-F reads and writes FD-5 disks, with write-back and savestates), but no real FD-5 images or CP/M boot disk are local, so CP/M and the unit's own DOS commands are untested. **Colour Genie**: the EG2013 reads single-sided `.cgd` and `.td0` disks (lists, loads and runs games); double-sided `.cgd` images still fail and the WD2793 timing is unverified. **TI-99/4A**: double density works on the SNUG BwG card, the CorComp card is incomplete. **Acorn Atom**: the 8271 reads, but a full `*DOS` session is untried. **Einstein**: the blank-screen games were the I/O decode (fixed: Chuckie Egg and Disco Dan run, write-back tested); a full TOSEC survey remains, and some TOSEC disks have deleted directory entries. **Jupiter Ace** (Deep Thought: formats its own blank `.dti`, DSAVE/CAT/DLOAD and write-back work; no public images to check against). **Sharp MZ** (the MZ-1E05 and MZ-80FD are built and their ROMs boot and write disks they format; no MZ-700 or MZ-80K disk software survives locally; the MZ-1E14 and MZ-800 Quick Disk are next) |
| **High-level only** | **Commodore PET**: the IEEE drives are emulated at the DOS level, not by running their ROMs; sequential and relative files and the command channel are incomplete |
| **Working** | **Mattel Aquarius** (the Quick Disk, 2026-12-14), ZX Spectrum (+3, +D, DISCiPLE, Opus, Beta 128, Didaktik), Amstrad CPC, PCW, SAM Coupé, BBC Micro, Electron, C64, C65 (its own F011 and 3.5-inch drive, a 1541 or 1581 beside it), C128, VIC-20, C16/Plus4 (true 1541/1551/1571/1581), Atari 8-bit, Apple II, Dragon/CoCo, Oric, MSX, MTX, TRS-80 (CLOAD by name, 2026-12-21), Lynx, Exidy Sorcerer (Micropolis CP/M; the video/disk unit's drives are fitted but no image for it is local), **Enterprise** (EXDOS boots IS-DOS), **Spectravideo** (Disk BASIC and CP/M; track 0 is laid down as MFM, not FM), **VTech** (VZ DOS, with write-back), ZX81 (Larken LDOS; no original Larken images, `.lark` defined from the ROM), **Sharp X1** (2D, D88 and HFE, with write-back) , **Sharp MZ-2500** (D88 and Extended DSK, with write-back) |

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

The per-core table moved to the backlog (2026-12-21): [backlog.md](backlog.md), "Core open items".

## Not recorded in a core's doc

- **Model pictures still missing**: backlog 24, and the list at the end of `ui/models/README.md` of the models no usable
  free photograph was found for.
