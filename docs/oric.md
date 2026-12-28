# The Oric: the Oric-1, the Atmos, the Pravetz 8D and the Telestrat

Status: **built, 2026-12-11** (overnight, on `night/oric`). The Oric-1 (48K and 16K, BASIC 1.0) and the Atmos
(BASIC 1.1) boot to BASIC, take typing and load tapes through the ROM; the Microdisc and Jasmin disk
interfaces are there with the Oric disk images. The Telestrat was added on 2026-12-25. §9 has the test results, §10 what is left.

References, firmware and media are kept local under `tests/data/local/oric/` and
`tests/data/local/firmware/oric/` (gitignored). Nothing there is committed.

## 1. Summary

| Part | In Vitrine | Notes |
|---|---|---|
| 6502A at 1 MHz | `devices/cpu/m6502` (NMOS) | The ULA gives the CPU every other half-cycle: no contention, no stretching |
| The ULA (HCS 10017): video and paging | `cores/oric/ula.*`, `machine.cpp` | A cycle at a time: serial attributes, HIRES, double height, blink, 50/60 Hz |
| 6522 VIA | `devices/io/via6522` (b2's) | The keyboard rows, the AY's bus, the printer, the tape motor and in/out, T1/T2 |
| AY-3-8912 | `devices/sound/ay3891x` | At 1 MHz, mono; its port A drives the keyboard's columns |
| Keyboard | `cores/oric/keyboard.*` | 8 x 8 matrix: VIA PB0-PB2 the row, the AY's port A the columns, PB3 the sense |
| Tape | `devices/storage/tape/formats/oric_tap`, the shared deck | .TAP as the ROM writes it, WAV, CSW; motor relay; loader acceleration |
| Printer port | `machine.cpp` | Port A's data, PB4 the strobe, CA1 the ACK |
| Joysticks | `machine.cpp` | IJK (printer port), PASE/Altai (port A) |
| Microdisc (FD1793) | `devices/storage/floppy/controllers/wd1772` (`set_1793`) | Its EPROM at E000, the overlay RAM, the control register at &314 |
| Jasmin (WD1770) | the same, `set_1770` | Its ROM at F800, the overlay RAM, the latch at &3F8 |
| Disk images | `devices/storage/floppy/formats/oric` | MFM_DISK, ORICDISK, the Jasmin's raw images; written back as MFM_DISK |
| Video out | `devices/video/crt_monitor` | A TV (RF, the default), an RGB monitor, or the clean picture |

## 2. The machines

| Model | Year | RAM | ROM | Notes |
|---|---|---|---|---|
| Oric-1 16K | 1983 | 16K (4116s: A14, A15 not decoded, so RAM repeats; the screen at &3B80) | BASIC 1.0 | |
| Oric-1 48K | 1983 | 64K chips: 48K, and 16K of overlay RAM under the ROM (reached through the expansion port's MAP) | BASIC 1.0 | The tape routines' bugs (no parity check, the fast/slow mix) |
| Oric Atmos | 1984 | As the 48K Oric-1 | BASIC 1.1 | A real keyboard with FUNCT; the tape bugs fixed; the same board otherwise |
| Telestrat | 1986 | 48K, and 16K in bank 0 | Telemon 2.4 in bank 7, two cartridge ports | A second 6522, a 6551, joystick ports and the disk controller built in (§3.6) |
| Pravetz 8D | 1985 | As the Atmos | Pravetz BASIC (1.1 with Cyrillic) | Bulgarian; C/L and ^ keys; its Disk II drives not emulated |

**Defaults:** the Atmos. Most software runs on both; a few early titles need BASIC 1.0's entry points.

The **Pravetz 8D** (1985, Bulgaria's Atmos) is built as a fourth model: an Atmos with its own ROM (BASIC 1.1
with Cyrillic, "ПРАВЕЦ-8Д"), its keyboard (Latin and Cyrillic legends, a C/L key for the alphabet at matrix
row 3 column 5, ^ at row 7 column 6: MAME's `prav8d` matrix) and tapes. Its disk system, an Apple II Disk II
controller with the 8D's own boot ROM (`8dos.rom`), is a different floppy model altogether and isn't built.

## 3. The hardware

Sources: Clock Signal (Thomas Harte's emulator, `Machines/Oric/`, MIT: its VSYNC lines and line counts); MAME's driver (`src/mame/tangerine/oric.cpp`, `bus/oricext/microdisc.cpp`, `jasmin.cpp`,
`lib/formats/oric_dsk.cpp`, `oric_tap.cpp`: **BSD-3-Clause**, Olivier Galibert and Kevin Thacker, ported where
noted); the Oric MiSTer core's ULA (`rtl/ula.vhd`, BSD-3-Clause, seilebost and d18c7db, after Mike Brown's
unofficial ULA guide: read for the ULA's timing); **Oricutron** (`github.com/pete-gordon/oricutron`: **GPL-2.0
only**, so read for behaviour and never copied); the ROMs themselves, disassembled.

### 3.1 The memory map

| Address | What |
|---|---|
| 0000-02FF, 0400-BFFF | RAM (16K: A0-A13, repeated) |
| 0300-03FF | Page 3: the VIA (A0-A3, repeated every 16 bytes) unless the expansion port claims an address |
| BB80-BFDF | The text screen (40 x 28); HIRES uses A000-BF3F with its last three text rows at BF68 |
| B400 / B800 | The standard and alternate character sets in text mode (9800 / 9C00 in HIRES) |
| C000-FFFF | The ROM; with ROMDIS (the expansion port) the overlay RAM, or a disk interface's EPROM over it |

### 3.2 The ULA

A cycle-level model (`ula.cpp`), timed as the MiSTer core's reconstruction of the ULA has it:
- A line is 64 cycles. The horizontal counter H fetches column H (0-39) in the first two thirds of the
  microsecond (phase 1: the character or HIRES byte; phase 2: the character's pattern), before the 6502's
  third; the cell's six pixels go out during H + 1, so the picture is H 1-40. **A write by the CPU is seen by
  the ULA from the next cycle.**
- HSYNC is H 49-53; from H 49 the line's attributes return to white ink, black paper and the plain style.
- A field is 312 lines at 50 Hz or 264 at 60 Hz (Oricutron and MAME count 264; the MiSTer core 261), chosen as
  each line ends by the mode attribute's frequency bit. Lines 0-223 are the picture; VSYNC is lines 256-259
  (50 Hz) or 234-237 (60 Hz), as Clock Signal (Thomas Harte's emulator, MIT) has them; Oricutron measured the
  pulse on CB1 (with the VSync cable) at 260 us, four lines; the MiSTer core has two lines from 258.
- A byte with bits 5 and 6 clear is a serial attribute (ink, style, paper, mode by bits 3-4): it applies to its
  own cell, which shows paper, and to the rest of the line (the mode, until changed). Attributes act only inside
  the picture: one in a border or a blanked line changes nothing.
- HIRES is for lines 0-199 only; lines 200-223 are always text, from BF68. The character set follows the mode
  bit (9800 with HIRES on) even on those lines.
- Bit 7 inverts a cell (both colours). Blinking cells show paper while bit 4 of the field counter is set (16
  fields on, 16 off: Oricutron and the MiSTer core, whose ULA follows Mike Brown's analysis of the chip, agree;
  MAME's and Clock Signal's 32 are not followed).
- Double height takes the pattern row from (line / 2) & 7, so a double-height row's top half shows on an even
  text row and its bottom half on the next.
- Power-on: 50 Hz text (Oricutron's choice; the ROM sets it at once).

The ULA's colours are the eight pure RGB ones. The border is always black.

### 3.3 The VIA, the AY and the keyboard

From MAME's driver (`via_a_w`, `via_b_w`, `update_psg`, `update_keyboard`):
- Port A is the data bus to the AY and the printer.
- CA2 is the AY's BC1 and CB2 its BDIR: both high latch the register address, BDIR alone writes, BC1 alone
  reads the AY onto port A. Vitrine acts on each change of mode or data while the mode holds (so a held write
  isn't repeated: R13 would restart the envelope).
- PB0-PB2 select the keyboard row, the AY's port A (output) selects the columns (low), and PB3 reads high while
  a selected key is down. PB4 is the printer's strobe, PB6 the cassette motor's relay, PB7 the tape output.
- CB1 is the tape input (or VSYNC through the "VSync cable"), CA1 the printer's ACK.
- The VIA is b2's half-cycle model: `phi2_leading`, the 6502's access, then `phi2_trailing`, each microsecond.

### 3.4 The tape

The ROM writes with T1 free-running on PB7 and reads with CB1's edge flag and T2, both disassembled from BASIC
1.0 and 1.1 (`E5C6`/`E65E` write a byte, `E630`/`E6C9` read one, `E67D`/`E71C` wait for an edge):
- a bit is a 210 us half-cycle and then 210 us (1) or 418 us (0); the slow mode (CSAVE ,S) sends 16 or 8
  half-cycles;
- a byte is a start bit, eight data bits from bit 0, an odd parity bit and three stop bits, after one more half
  cycle;
- the reader measures the time between active CB1 edges with T2 (a short one is a 1) and finds each byte by its
  start bit; it works whichever way round the edges fall.

The .TAP holds only the bytes; `oric_tap.cpp` rebuilds the signal exactly as the ROM writes it (§7).

**Loader acceleration** (on by default, as the other cores): the ROM's edge loop (`LDA &030D : AND #&10 :
BEQ`, nine cycles a pass, interrupts off) is recognised at its fetch. While no edge is near, its passes are
skipped: the VIA runs through them (so T2 measures every pulse at its true length), the tape moves on, and the
rest of the machine doesn't see the time pass. Every program that loads through the ROM's routines is
accelerated; a custom loader is played in real time.

### 3.5 The disk interfaces

**Microdisc** (Oric's own, 1984; MAME's `microdisc.cpp`, Oricutron's `disk.c`):
- an FD1793 at &310-&313 (1 MHz), its INTRQ on &314's bit 7 and DRQ on &318's (active low);
- the control register at &314: bit 0 enables INTRQ onto IRQ, bit 1 the Oric's ROM (clear: ROMDIS, the overlay
  RAM), bit 3 single density, bit 4 the side, bits 5-6 the drive, bit 7 clear the EPROM at E000-FFFF;
- at reset it is 0: the EPROM is in and boots the disk (Oric DOS, Sedoric...);
- the FD1793's head load runs the drive's motor (MAME). `Wd1772::set_1793` (the Didaktik's 2797 with the
  1793's differences: no SSO, the side compared only with C, IBM lengths).

**Jasmin** (Tangerine/Hugh Fellows' rival, 1983; MAME's `jasmin.cpp`):
- a WD1770 at &3F4-&3F7 (DRQ wired to IRQ);
- a 74LS259 latch at &3F8-&3FF (bit 0 of the data to the latch bit the address names): the side, the FDC's
  reset, the overlay RAM (all of C000-FFFF), ROMDIS (its 2K ROM at F800-FFFF, RAM below it), and the four drive
  selects;
- its BOOT button sets ROMDIS and resets the 6502 (the controller's "Jasmin Boot").

Two drives (A and B) are offered on each.

### 3.6 The Telestrat

From MAME's driver (`telestrat_state`) and from Telemon itself, disassembled. An Atmos whose ROM is replaced by eight banks of 16K at
C000-FFFF, with these at page 3 (the first VIA only at &300-&30F; nothing answers between the others):

| Address | What |
|---|---|
| &310-&313, &314, &318 | The Microdisc's FD1793, control and DRQ, without its EPROM and its paging bits |
| &31C-&31F | A 6551, for the Minitel or a modem. Nothing is plugged into it |
| &320-&32F | The second 6522. Port A bits 0-2: the bank. Port B bit 6 low: the left joystick on bits 0-4 (right, left, fire, down, up, low when pressed); bit 7 low: the right one |

- Bank 0 is RAM, 7 is Telemon, and the two cartridge ports have 1 to 6. The cartridges sold with it are Telematic in 4, Teleass in 5 and
  Hyper-Basic in 6 (MAME's places). At reset the second VIA's port A floats high, so bank 7 is in.
- **An empty bank floats.** Telemon reads each byte of a bank's last page twice, with a wait between, and takes the bank for empty when any
  of them changed. Vitrine gives such a read what the ULA last fetched, as the 6502 shares the RAM's data bus with it. With a fixed FF there,
  Telemon took three empty ports for ROMs and wrote their names in rubbish.
- The button resets the 6502 and the VIAs rather than giving an NMI; Telemon knows a warm start by a byte at &2FA.
- It starts from a disk and asks for one while drive A is empty; the disk's system (Stratsed) then offers Telematic or a language. A game's
  disk starts alone.

## 4. Firmware (local only)

| Id | File (local) | SHA-1 | Source |
|---|---|---|---|
| `oric.basic11` | `basic11b.rom` (16K) | `9451a1a09d8f75944dbd6f91193fc360f1de80ac` | Oricutron 1.2's Amiga release on Aminet (`misc/emu/oricutron.lha`); MAME's `orica` set has the same |
| `oric.basic10` | `basic10.rom` (16K) | `333116e6884d85aaa4dfc7578a91cceeea66d016` | The same (MAME's `oric1`) |
| `oric.microdisc` | `microdis.rom` (8K) | `0d2ef6e67322f48f4b7e08d8bbe68827e2074561` | The same (MAME's `microdisc`) |
| `oric.jasmin` | `jasmin.rom` (2K) | `70e59b8abd67092f050462abc6cb5271e4c15f01` | The same (MAME's `jasmin`) |

| `oric.pravetz8d` | `pravetzt.rom` (16K) | `7afc276cb118adff72e4f16698f94bf3b2c64146` | The same (MAME's `prav8d`) |

| `oric.telemon` | `telmon24.rom` (16K) | `86fc8dc0932f983efa199e31ae05a4424772f959` | MAME's `telstrat` |
| `oric.hyperbasic` | `hyperbas.rom` (16K) | `f5f70a0eb59f8cd6c261e179ae78ef906f68ed63` | The same |
| `oric.teleass` | `teleass.rom` (16K) | `9e9af51dae3199cccf49ab3f0d47e2b9be4ba97d` | The same |
| `oric.telematic` | `telmatic.rom` (8K) | `35f92a0477a88f5cf564971125047ffcfa02ec10` | The same |

Also local, for later: `8dos.rom` (the Pravetz 8D). The UK variants of BASIC 1.0 and 1.1 are declared as acceptable.

## 5. Controls

The keyboard as named buttons in the matrix's order (BizHawk style, the Oric's legends): `Key ESC`, `Key 1`...,
`Key DEL`, `Key CTRL`, `Key RETURN`, `Key Left SHIFT`, `Key Right SHIFT`, `Key FUNCT` (the Atmos and the Telestrat), the arrows,
`Key SPACE`. `Reset Button` is the button underneath (an NMI: BASIC's warm start); `Power`; `Jasmin Boot`
with a Jasmin. With a joystick interface, and always on the Telestrat, `P1`/`P2` `Up`, `Down`, `Left`, `Right`, `Fire`. The cassette's keys
as the other cores. The on-screen keyboard draws the Oric-1's or the Atmos's layout.

## 6. Settings

| Setting | Kind | Values |
|---|---|---|
| Model | sync | Atmos (default), Oric-1 48K, Oric-1 16K, Pravetz 8D |
| Disk interface | sync | Microdisc (default; None without its EPROM), None, Jasmin |
| Joystick interface | sync | None (default), IJK, PASE/Altai |
| Start media when inserted | sync | on |
| Auto start/stop tape | sync | on |
| Accelerate loaders | sync | on |
| Printer | sync | off |
| VSync cable | sync | off |
| Volume | cosmetic | 0-100 |
| TV or monitor | cosmetic | TV (RF, default), RGB monitor, Clean |

## 7. Media

- **Tape** (`tap`, `ta1`-`ta9`, `wav`, `csw`, `wv`): the Oric .TAP (`oric_tap`), each file a block named by its
  name, type and addresses; WAV and CSW play as recorded, and WavPack (`.wv`, TOSEC's recordings) is decoded to
  a WAV first (`tape/formats/wavpack`, libwavpack). Recording (Record Tape) takes PB7 and writes a CSW.
- **Multipart games** (TOSEC's `[Multipart]` set): a game's later parts are .TAP files named `.ta1`-`.ta9` (a few
  `.bas`, `.bin`, `.l` or a number) beside its `.tap`. Opening any part, or a zip of them, makes one tape of them
  all, the `.tap` first and then `.ta1`, `.ta2`... (`merge_files`; the host offers a file's fellows of the same name
  in its folder, `host::merge_siblings`, recorded in movies as the file's path with `|+`). A part that isn't a
  .TAP keeps the set from merging, and the files go in one by one.
- **Slow-format recordings**: a WAV, CSW or WavPack in the Oric's slow format (a 0 as four 1200 Hz cycles) has
  `CLOAD"",S` typed instead of `CLOAD""` (found by its runs of long half-cycles; a .TAP is always fast).
- **Disks** (`dsk`, `hxcstream`, `raw`, and the flux formats): MFM_DISK, ORICDISK and the Jasmin's raw images
  (`formats/oric`); HFE and the other flux formats through the shared loader. A flux dump kept as one file per
  track (TOSEC's `[HXCSTREAM]` sets, a folder of `trackNN.S.hxcstream` per disk side; KryoFlux `.raw` likewise) is
  opened by any one of its files, or as a zip: the folder's files make the disk. A disk the machine wrote to
  is written back as an MFM_DISK. The media library reads and writes Sedoric's files. A Sedoric *slave* disk holds files but no DOS (*Hellion*,
  *Mushroom Mania*): started from, it says "DOS is altered !" and stops, as on the machine, until a master disk has been started.
- **The Microdisc is fitted by default**: most Oric disks are for it. With drive A empty at power-on it starts
  BASIC (its EPROM paged out, as the EPROM's own code does once it gives up) rather than waiting at "insert system
  disc", so tapes load with it fitted; a disk then put in drive A powers the machine on again to boot it (only
  while it hasn't booted a disk: a swap later is just a swap). Part of Start media when inserted.
- TOSEC 2024 (`tests/data/local/oric/tosec2024`, local only): every DSK, HxC set, multipart game and WavPack
  tape goes in (the sweep in the day log); Sedoric boots from the HxC sets, the Minigame Compo disk runs, Bozy's
  three parts load, and Oric Chess loads from its slow-format WavPack recording.
- Snapshots: Oricutron's `.sna` is its own internal dump; not supported (§10).
- **Start media when inserted** (a sync setting, on by default, as the C64's): a tape put in while BASIC waits
  (its ReadKey running from the ROM: C5E8 in 1.1 and the Pravetz, C5F8 in 1.0) has CLOAD"" typed on the
  keyboard matrix, a key every six frames; a disk put in drive A of a Jasmin presses BOOT once BASIC is up
  (Clock Signal does the same). The typing is part of the state, so movies replay it.
- **Recording**: Record Tape takes PB7 (T1's output, `Via6522::pb7()`); the motor relay follows PB6 once it has
  held for 2 ms (the ROM's CSAVE pulses it off for microseconds as it sets the VIA up), and a recording goes on
  while the relay opens and closes (RECORD and PLAY stay down), ending with Stop.

## 8. Video and sound

- The ULA's signal goes to a `CrtMonitor`: a TV through the modulator (`Profile::tv`, the default: most Orics
  were plugged into a TV) or an RGB monitor (`Profile::c1084s`); 6 MHz pixels, 384 a line, the picture 96
  pixels after the line sync. **Clean** gives the ULA's picture exactly: 240 x 224 with a 24 x 16 black border,
  its pixels 59/48 as wide as tall (6 MHz pixels on PAL's 14.75 MHz square grid, each line two rows of 576).
- The AY at 1 MHz, mono, through the band-limited synth at 48 kHz.

## 8a. Debug services

`MemoryDomains` (RAM: 48K or 16K; the overlay RAM; the ROM; the System Bus, as the 6502 sees it, page 3 and the
paging included, read without side effects), `Debuggable` (A, X, Y, S, P, PC), `Disassembler` (NMOS 6502),
`Tracer`, `ExecHooks` (the exec and step hooks, page 3's writes, and the RAM access hook: the CPU's data reads
and writes, not its opcode fetches, for the debugger's watchpoints), `SoundChipLog` (the AY at 1 MHz, for VGM),
`Printer`, `TapeDeck`, `DriveLight`, `DriveActivity` and `DiskInfo` with a disk interface, `OnScreenKeyboard`.

## 9. Tests and results

`src/cores/oric/tests/oric_boot_tests.cpp` and `oric_media_tests.cpp` (`[oric]`; local firmware and media, each
skipping without them), 12 cases, all passing:
- every model boots to `Ready` with its banner (Atmos, Oric-1 48K and 16K; the Pravetz 8D's Cyrillic banner);
- BASIC takes typing (`PRINT 6*7`);
- the determinism test (save at N/2, run to N, reload, replay, compare) on the Atmos and the Oric-1;
- a .TAP loads through CLOAD on the Atmos (accelerated, and in real time) and the Oric-1: Cyclotron, 4 KB, in
  500-550 frames accelerated against 1,550 in real time;
- a tape put in at BASIC's prompt loads by itself (the autostart types CLOAD"");
- a WAV loads: MAME's `castool convert oric` rendering of Cyclotron.tap (its own 4,800 Hz waveform);
- CSAVE records on a blank tape and CLOAD reads it back (after NEW, LIST shows the program);
- the .TAP's signal is the ROM's (periods checked); an MFM_DISK round-trips through the writer byte for byte;
  ORICDISK and Jasmin images read;
- Sedoric 3.006 boots to its menu and Pinforic's Sedoric lists its directory through the Microdisc;
- FT-DOS boots through the Jasmin (its BOOT button pressed by the autostart) to its prompt, as in MAME.

**Compared with MAME 0.289** (`mame orica`, run headless with a Lua script for snapshots; GPL-2.0+/BSD, run
only): the Jasmin's FT-DOS boot gives the same screen; Defense Force's four-file tape needs 500 s in MAME (no
acceleration) and loads here in 160 s; Sedoric disks whose DOS is a different build ("DOS is altered!", e.g.
Defense Force, Mr. Wimpy) stop there in MAME as here; `The_Entertainer.tap` (TOSEC, unnamed) fails its second
file in both.

**Tapes** (TOSEC, Atmos, a local batch script (outside the repository) driving `vitrine-cli run --script`: CLOAD,
screenshots at 50 and 100 s),
25 of 25 load and run: Centipede, Defense Force (by 160 s), Doggy (its second stage still loading at 100 s),
Frelon, Galaxians, Ghost Gobbler, Harrier Attack, The Hobbit, Hopper, Hunchback, Jogger, The Kilburn Encounter,
Krillys, Light Cycle, Loki, Lone Raider, Manic Miner, Mushroom Mania, Pengoric, Rat Splat, Scuba Dive, Super
Advanced Breakout, Xenon 1, Xenon - The Genesis Probe, Zorgon's Revenge.

**Disks** (TOSEC MFM_DISK): Sedoric 3.006, Pinforic, RANDOS and Don't Panic boot; FT-DOS through the Jasmin. The
Microdisc without a disk asks for one ("insert system disc"), as its EPROM does.

**Sound**: PING and the music demos (Rally-Xs) play through the AY.

**The Telestrat** (2026-12-25): all nine TOSEC disks start (Stratsed 2.0c and 2.0E, Hypercat, the QVC word processor, Oric Animations, and
the game Méfiez-toi de Méphisto); Hyper-Basic calculates, saves to the disk and loads again. TOSEC's "Arcade No 2" flux set hasn't been tried.

**Without anyone's ROMs**: `tests/roms/oric` tests every model, the RAM under the ROM through each disk interface, the picture, sound,
printer, joysticks and every key.

No hardware test suite for the Oric's ULA or VIA was found (the Oric forums mention a boot-time VIA timing
screenshot only); the ULA's timing follows the MiSTer core's reconstruction and Clock Signal.

## 10. Open items

- The Pravetz 8D's Disk II (§2).
- The Telestrat: nothing on its serial port (so the Minitel programs have nobody to talk to), no way to put in another cartridge's ROM (the
  one that makes it an Atmos isn't among the known dumps), drives C and D, `.prg` files (Cross Chase, for a much later system), no free
  photograph for its card.
- Oricutron's snapshot format.
- The slow tape encoding for a .TAP (not recorded in the format).
