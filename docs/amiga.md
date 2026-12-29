# Commodore Amiga: research and plan

Status (2026-12-20): **working core** (core id `amiga`). The Amiga 500, 500 Plus, 600 and 2000 boot Kickstart 1.2,
1.3, 2.04, 2.05 and 3.1; the AGA Amiga 1200 and 4000 (vAmiga's Alice and Lisa, a 68EC020 and 68EC030) boot their
Kickstart 3.0 and 3.1 (the ECS A3000, a real 68030, has its own section below), from the whole ROM or MAME's two chips (each byte-swapped, combined by the core), and run AGA
games (Pinball Fantasies AGA from its WHDLoad pack); Workbench 1.3 boots from an ADF in DF0 to the AmigaDOS prompt, and from an HDF in DH0 to the
Workbench; IPF originals load (Insanity Fight, the Shadow of the Beast rolling demo). The
emulation is **vAmiga's own, vendored** (`src/cores/amiga/vamiga/`, MPL-2.0, the user's choice on 2026-12-19 over a
hand port), with Vitrine's core around it (`src/cores/amiga/`). The 68000 is Moira (vAmiga's copy); Vitrine's own
copy of Moira (`src/devices/cpu/m68000/`, passing the whole SingleStepTests suite) is for the Atari ST.

What works: the four models and seven Kickstarts as settings, PAL and NTSC, chip and slow RAM, one to four floppy
drives (two by default, as most Amigas had: an external DF1 on the A500, A500 Plus, A600 and A1200, a second
internal one in the A2000 and A4000; the CDTV one, its external 1011) with ADF, extended ADF (raw MFM), DMS and IPF images, gzipped ones too (`.adz`), an Amiga executable (`.exe`: vAmiga
writes it to a bootable OFS disk whose startup-sequence runs it) and a 720 KB PC disk image (`.img`, its tracks in the PC's
MFM, for CrossDOS) (queues, drive sounds, the
drive light), a hard disk (below), the keyboard (every key, the on-screen A500 keyboard),
a mouse or joystick in port 1 and a joystick in port 2 (one, two or three buttons, or a CD32 pad; the "Ports"
settings), the four-player adapter on the parallel port (P3 and P4, wired as Commodore's Amiga Mail IX-1 gives it:
the data lines and BUSY/SEL), up to four hard disks (DH0 boots), Fast
RAM, WHDLoad packs (below), presets (A500 with or without the A501, A500 Plus, A600, A2000, a WHDLoad machine;
[machine-configuration.md](machine-configuration.md)), 48 kHz stereo audio, savestates (vAmiga's snapshot inside Vitrine's state)
that restore byte for byte and replay exactly (below), memory views (System Bus, Chip RAM), the 68000's registers and disassembly, the period monitors as bezels
(the core's Monitor setting: the 1080, 1081, 1084S, 1084S-D, 1083S, 1085S, 1942, 1950, 1960, a CM8833 or a TV;
Automatic picks each model's usual one) and libretro box art.

Lag frames: a frame is lagged when the machine read none of its controls: the custom chips' JOY0DAT, JOY1DAT, POT0DAT,
POT1DAT and POTGOR, CIA-A's port A (the fire buttons) or its serial register (the keyboard). vAmiga counts those reads
for Vitrine (a patch in `tools/vamiga/vendor_vamiga.py`, marked "Vitrine:"). Once Kickstart's exec is running its input
handler reads the mouse counters every vertical blank, so only the reset, the memory check and programs that take the
machine over without reading the controls give lag frames (test `[amigalag]`).

**IPF.** vAmiga reads no IPF, so Vitrine decodes it with its own reader (`devices/storage/floppy/formats/ipf`) and
hands vAmiga an extended ADF of raw MFM tracks, one bit per cell (`amiga_media.cpp`). A track the IPF has no data for
(its "noise" density: unformatted on the original) is filled with seeded noise, as vAmiga fills its own blank tracks.
The extended ADF has no place for weak bits, so they read as stored.

**Hard disk.** The media slot after the floppy drives, "Hard disk (DH0:)", takes an HDF (`.hdf`, gzipped `.hdz`):
a bare partition (an ADF is one too) or a whole disk with its RDB. It goes on vAmiga's own autoconfig controller, which
Kickstart 1.3 and later boot from (vAmiga patches 1.2). The controller is found only at power-on, so fitting or
removing the disk restarts the machine. A disk under 256 MB lives in memory and is part of every savestate (vAmiga's
snapshot holds it), so writes to it are saved with the state and a replay sees the same disk.

**Large hard disks** (2026-12-21, backlog 27). From 256 MB up (`host::kStreamedMediaBytes`) an image is never read into
memory: `read_media_files` hands it over as a streamed `MediaFile`, the Session adds it with `add_media_file`, and
the core's `MediaBay::add_file` attaches it with vAmiga's lazy image (`HardDrive::init(path)`), which reads 4 KB pages
as the machine asks for them. On Windows its buffer reserves address space and commits pages as they are read (Vitrine
patch: `malloc` committed the whole size up front). The file is never written: the drive is read-only to the file
(write-through is NEVER), and what the machine writes stays in memory. vAmiga's snapshot holds only the file's path,
so the Amiga state (section version 6) carries the written pages (`dhN_written`) and puts them back after loading.
The medium's identity is a SHA-1 of the file's size and 64 samples of 64 KB through it (`host::sampled_sha1`,
recorded as `sampled:<hex>`); a movie finds the file where it was recorded. Other Vitrine patches for big disks: file
sizes through `std::filesystem` (Windows' `stat` fails from 2 GB), up to 255 heads (HDToolBox and WinUAE give large
drives 255), and direct SCSI (`HD_SCSICMD`: READ/WRITE 6/10/16, READ CAPACITY, INQUIRY, TEST UNIT READY and the
like), which PFS3's `PDS\3` uses for everything. vAmiga's controller already had TD64 and NSD for disks beyond 4 GB.

**Changes to a large hard disk** (2026-12-22, backlog 35) are kept in a file beside the image, `<image>.vtd`, and put
back when the image next goes in; the image is left as it was. `host::ImageChangesKeeper`
(`src/host/media/image_changes.h`) does it for the Session, through the media bay's `file_writes`, `file_parts` and
`write_file_part`:
- **Options:** the GUI's "Keep changes to large hard disk images" (on) and "Write those changes into the image too"
  (off); `vitrine-cli run --image-changes keep|write` (nothing is kept without it, so automated runs repeat).
- **The file** holds the 4 KB pages written, the image's size and sampled identity, and a SHA-1 of itself. One that is
  damaged, or made for another image, is neither used nor overwritten, and the user is told. It is written whole beside
  the old one and renamed over it.
- **When:** once the machine has written nothing for a couple of seconds, before a state loads or the disk goes out,
  and as the machine stops.
- **States:** a loaded state's disk becomes the one kept, so an old state takes the disk back in time; the file as it
  was is kept as `<image>.vtd.bak`.
- **Movies:** nothing is saved while one records or plays, nor after one has played until the machine is restarted. A
  recording that starts with changes in place starts from a state, at power-on too, so the movie carries them.
- **Into the image** (the second option): as the machine stops. The changes file is first marked as going in, so if
  that is interrupted the next session still puts every page back. The image's sampled identity can change, and states
  and movies made with it before are then refused; the option says so.

**Resets** (2026-12-21, backlog 30). The Reset control is the keyboard's reset (Ctrl-Amiga-Amiga): every chip and board
resets, as on the reset line, and so does the CPU, which starts again from the vectors in ROM; RAM is kept, so
reset-proof programs survive. A program's RESET instruction (exec's ColdReboot, LoadModule) resets the chips and boards
and leaves the CPU to jump back into the ROM itself. Either way the autoconfig boards (the hard drive controller, the
RAM boards, the CDTV's DMAC) unconfigure and are found again, so a reboot boots from DH0 again (vAmiga patch).

**Savestates and determinism** (2026-12-20). vAmiga's snapshot left out what it treats as the host's: the audio
pipeline's running state (the samplers' pending samples, the filters, the master volumes and the sample position), the
keys held, the mouse and its buttons, and the joystick (which it also cleared after every load). Restored, the sound
then drifted from the original and a held key or button could be lost. Vitrine's patches (marked "Vitrine:",
`tools/vamiga/vendor_vamiga.py`) put them in, and the core saves the controls it last sent vAmiga. The real-time clock
(the A2000's and A500 Plus's) read the computer's clock and time zone; it now counts emulated time from the sync
setting **Clock start** (`rtc_start`, default 1990-01-01 00:00:00), in UTC. The snapshot's preview picture and its
creation time are blanked, so the same machine gives the same bytes. `vitrine-cli verify-determinism` passes on every
model (test `[amigastate]`).

### The Amiga 1000

The A1000 (2026-12-22) is vAmiga's own (its A1000 preset: the old OCS Agnus, the 8520s, no clock) with its **boot
ROM** (`amiga.a1000_boot`, MAME's 252179-01 on the even bytes and 252180-01 on the odd, or those two chips; the 8 KB
dump of its program is known too). Only the program's first 8 KB go to vAmiga, which mirrors it and makes the 256 KB
writable control store (WOM) only for a ROM that small. Two ways to start, the **Kickstart** setting:

- **1.3 (the default) or 1.2:** the Kickstart is put in the WOM and write-protected before the machine starts, as after
  its Kickstart disk had been read; Kickstart's insert-disk picture follows. A reset keeps it, as on the machine.
- **"From a Kickstart disk":** the boot ROM waits (on a grey screen) for a Kickstart disk in DF0 and loads it into the
  WOM: "KICK" at the start of the first block, the 256 KB image from the second. Tested with a disk made from
  Kickstart 1.3's ROM (`[amigaboot]`).

512 KB of chip RAM by default (the front expansion most had; 256 KB as sold), two drives (the external 1010), the 1080
monitor's bezel on Automatic. The WOM is in vAmiga's snapshot with the ROMs. No card for the launcher yet
(ui/models/README.md).

### The Amiga 3000

The A3000 and A3000T (2026-12-23; models `a3000`, `a3000t`: the same board in a desktop case and a tower) are vAmiga's
A3000 preset (ECS, Fat Gary, Ramsey, the RP5C01 clock) with what it lacked added by `A3000_PATCHES` in
`tools/vamiga/vendor_vamiga.py` and by `src/cores/amiga/sdmac.*`:

- **Processor:** the 68030 and 68882 at 25 MHz, or the first model's 16 ("Processor speed"), on a clock of their own
  beside the chips'. Moira has the caches, bursts and MMU; the patches add the wait states (Ramsey's fast RAM with its
  bursts, the ROM, the 32-bit chip bus), the 68882's time (the tables of Motorola's user's manual, with the overlap of
  one instruction's tail and the next one's head) and the data cache's rule for writes that miss: with write allocation
  on, a byte or word write clears the entry's valid bit. Exec depends on that, as `Wait()` writes the task's state in
  user mode and an interrupt reads it in supervisor mode: without it Kickstart 3.1 hung at 16 MHz with a SCSI disk.
- **Memory:** 2 MB chip, 1 to 16 MB on the motherboard (Ramsey; 4 by default) and Zorro III RAM. An address nothing
  answers ends in Fat Gary's timeout, or a bus error when Kickstart has asked for one; an empty Zorro II space is ended by
  Buster and never gives a bus error (Kickstart looks for a cartridge at $F00000 with bus errors on).
- **SCSI:** the Super DMAC and WD33C93A at $DD0000 with up to four hard disks at IDs 0, 1, 3 and 4 and, by the "SCSI CD
  drive" setting, a CD-ROM drive at ID 2. The slots take what the other models' take: a whole disk with its RDB, or a
  bare partition (an ADF is one), which gets a rigid disk block of its own; from 256 MB up the file is read as it is
  needed and its changes are kept as above. The shared parts are in `src/devices/storage/scsi/`.
- **Reading CDs:** Workbench 3.1's own CD0 driver does it. Copy `CD0` from the Storage disk's DOSDrivers to
  Devs:DOSDrivers and `CDFileSystem` from the Extras disk's L to L:; its icon's Unit is 2 already. CD32 and CDTV titles
  want those machines' cd.device and don't start here.
- **Display enhancer** (Amber): the picture at 31 kHz, each line twice and an interlaced frame without flicker, on a
  1950 (Automatic's choice), 1942 or 1960. The cosmetic "Display enhancer" setting is the switch at the back: off, the
  VGA socket has the 15 kHz picture and these monitors show nothing. A 15 kHz monitor is on the RGB socket.
- **Clock:** the RP5C01 as its battery keeps it, in 24-hour mode. (vAmiga powers it on in 12-hour mode, at which
  Kickstart sets it back to 1978: `vitrineBatteryKept` is set for the A3000 and the A4000, the two with this chip.)
- **Kickstart**, three choices: 3.1 (the default) and 2.04 in ROM, or the first machines' 1.4 boot ROM, which loads
  Kickstart into fast RAM and maps it in with the MMU:
  - from the **SuperKickstart disk** in DF0 (preset "A3000 with SuperKickstart"): in the Kickstart Menu, click "Floppy"
    under "Kickstart 2.x" (or 1.3), then put a Workbench disk in when the insert-disk picture shows;
  - from a **hard disk** with a partition named `WB_2.x` (or `WB_1.3`) that holds `devs/kickstart`: it starts by itself.

- **Loading:** a floppy image, or a WHDLoad pack or hard disk image in the hard disk slot, starts by itself when the
  machine is switched on. A CD needs the `CD0` driver above; then `Dir CD0:` in a Shell.
- **Checked** (looked at, and tests `[amiga3000]`): the three Kickstarts; Workbench 2.04 and 3.1 from a floppy disk and
  from a SCSI disk, at 25 and 16 MHz; SuperKickstart from its floppy and from a hard disk; two hard disks written and
  read back, and a 700 MB image; files copied from a CD; Pinball Dreams and Datastorm by WHDLoad; Shadow of the Beast's
  rolling demo and BugMine 2 from floppy. CD audio has unit tests only. Datastorm's and Boulder Dash Professional's
  floppies don't run here, nor on the A1200 and A4000.
- **Speed:** SysInfo 4.4 gives 4584 Dhrystones and 4.78 MIPS, 1.00 times its own A3000/25, and 2.35 times an A600's
  chip RAM. It gives 0.30 MFLOPS; the only published range found for a 25 MHz 68882 is 0.33 to 0.50, method unstated,
  so that figure isn't confirmed. (Its loop is moves and additions with an FNOP after each.) The disassembler
  shows 68882 instructions as `dc.w`.

### Programmed beams: productivity and the multisyncs

ECS's programmable beam is a vAmiga patch (see [multisync.md](multisync.md)): BEAMCON0's VARBEAMEN with HTOTAL and
VTOTAL sets the line and frame, as Workbench 2's Multiscan (Productivity, 640x480 at 31.4 kHz) and Workbench 3's
Productivity and VGA drivers do. The Monitor setting decides what shows: the 1942, 1950 and 1960 take them; a 15 kHz
monitor (the 1080 to 1085S, a TV) shows nothing. A frame is drawn a row a line (two, interlaced) from VBSTOP, centred
between the horizontal syncs, blanked by HBSTRT/HBSTOP on AGA (with ECSENA and EXTBLKEN). Tested with Workbench 2.04's Multiscan, and Workbench 3.0's DblPAL (on a 1942), Multiscan
and Productivity Interlace on an A1200.

### The CD32

The CD32 is vAmiga's A1200 (AGA, a 68EC020) with the CD32's 1 MB ROM (`amiga.cd32`, 391640-03: Kickstart 40.60 in
the first half, the CD32's own ROM in the second, mapped at 0xE00000), no floppy drive, and **Akiko**
(`cores/amiga/akiko.*`), Vitrine's own port of the MiSTer Minimig CD32 (GPL-3.0-or-later: `rtl/akiko.v` for the
controller, Main_MiSTer's `akiko_cd32.cpp` for the drive) with MAME's chunky-to-planar converter (BSD-3-Clause).
MAME's own Akiko protocol (a TOC command, no compare registers) does not boot the CD32 ROM; MiSTer's does.

- **Reached from vAmiga** through a patch on the CIAs' mirror pages: 0xB80000-0xB8FFFF goes to Akiko's handlers
  (plain function pointers); a second patch calls Vitrine at the end of every line, which steps the drive and raises
  INT2 while Akiko's requests and enables meet.
- **The controller:** the command ring (at +0x200 of its base) read by DMA up to the transmit compare index, the
  answers written to the receive ring up to its compare index, the transmit-done, receive-done, drive and sector
  interrupts, the sector buffers (the highest one asked for first: the counter in byte 3, the raw sector from byte 4,
  a zeroed area at 0xC00), the 24C08 NVRAM on its I2C lines (in the state), chunky to planar.
- **The drive keeps its own time** (the user's point: games are written against the real drive): it says "CHINON
  O-658-2 24"; spins up for 8.8 s from cold (3.5 s after a disc change) before its TOC can be read; the TOC comes as
  packets from the lead-in, each point three times, 1.67 ms apart; seeks take 19 to 102 sector times by distance (the
  drive's measured table); sectors arrive every 13.3 ms at single speed, 6.7 ms at double; CD audio plays at single
  speed with its start and end notices; commands wait 1 ms before the drive takes them.
- **CD audio** is read off the disc at 44.1 kHz and mixed into the 48 kHz output beside Paula, at half scale.
- **No keyboard as sold** (2026-12-21, backlog 23): the CD32 has no key controls and no on-screen keyboard. Its AUX
  socket takes an Amiga keyboard (and the SX-1 and SX32 expansions add a keyboard port): the "AUX keyboard" sync
  setting (Ports, CD32 only, off) gives it the usual keyboard.
- **The CD32 pad** (Joystick buttons: CD32 pad, the CD32's default, and offered on every model): a vAmiga patch after
  the Minimig's `userio.v` (GPL-3.0-or-later). Pin 5 driven low through POTGO selects its pad mode; an 8-bit register
  loads the buttons (blue, red, yellow, green, forward, reverse, play, then 1, active low) while it is high, each rising
  edge of the fire line (the CIA's output) shifts it, and pin 9 reads its top bit. Controls: Fire (red), Fire 2
  (blue), Yellow, Green, Forward, Reverse, Play. International Karate + starts from it.
- **Discs:** the CD slot takes a cue sheet with its files (a zip, or a .cue whose files share its name), a CHD or an
  ISO, through `devices/storage/optical/cd_image`. A disc is in the state by its hash only.

- **CIA-A's PA0 is the CD audio's mute**, not the ROM overlay (a vAmiga patch): on the CD32 the overlay holds only
  from reset until Kickstart makes PA0 an output, and the cd.device raises PA0 to play. vAmiga took it as the
  overlay, so Kickstart's ROM came back over chip RAM, stack and vectors, the moment Pinball Fantasies began to play.

Tested (local, Redump dumps): International Karate + and Fly Harder boot to their titles and attract screens;
Pinball Fantasies to its table menu.


### The CDTV

The CDTV (1991) is vAmiga's A500 with a Fat Agnus (8372, 1 MB of chip RAM), the OKI clock, Kickstart 1.3 and the
CDTV's 256 KB extended ROM at 0xF00000 (`amiga.cdtv`, or its chips `amiga.cdtv_hi` 391008-01 on the even bytes and
`amiga.cdtv_lo` 391009-01 on the odd; cdtv.device 35.9), and the **DMAC** (`cores/amiga/cdtv.*`), Vitrine's own port
of MiSTer's Minimig CDTV (GPL-3.0-or-later: `rtl/cdtv_bridge.v` for the DMAC and its 6525 TPI, `rtl/cpu_wrapper.v` for
its autoconfig identity, `rtl/cdtv_nvram.v` for the battery RAM, Main_MiSTer's `cdtv_cd.cpp` for the drive).

- **Reached from vAmiga** through a Zorro II board Vitrine adds first in the autoconfig chain (`VitrineBoard`, a vAmiga
  patch: Commodore West Chester's product 3, 64 KB, configured at 0xE90000 by Kickstart), whose page goes to the
  DMAC's handlers; another patch sends 0xDC8000-0xDCFFFF (beside the clock) to the 16 KB battery-backed RAM (in the
  state, and kept between sessions as the CDTV's save RAM, `CDTV-nvram`, as the CD32's 1 KB NVRAM is, `CD32-nvram`). The line hook steps the drive and raises INT2 for the DMAC or the TPI.
- **The DMAC:** commands to the drive go out through a FIFO at 0xA1 and its answers come back there; the sector FIFO
  (8 KB) is drained by the DMA a word at a time into memory (ACR, WTC), with its end interrupt; the TPI latches the
  drive's status change (STCH), answer ready (STEN) and the subcode clock (SCOR, about 1/74 s), prioritised as the
  6525 does; port B shifts the CD audio volume into the DAC.
- **The drive** (a Matsushita CR-511: "MATSHITA0.96") keeps its own time: sectors every 13.3 ms (single speed) after
  a read command, 500 ms seeks, status-change notices repeated every 250 ms after a disc goes in until a command comes,
  700 ms for a changed disc to settle, play start and end notices (the end one repeated every 60 ms until acknowledged);
  CD audio at single speed, mixed beside Paula at the volume the program set.
- **No front panel or remote yet:** the CDTV's infrared pad and its front-panel keys are not modelled; the joystick
  and mouse ports are. Looked into 2026-12-22: the remote's infrared is decoded by a MOS 6500/1 (U75, 252609-02) whose
  program reaches the Amiga only through the keyboard's clock and data lines (MAME's `cdtv_state::rccpu_porta_w`);
  the final part's ROM is undumped (MAME: NO_DUMP), the only dump is a pre-production player's external EPROM
  (`cdtv_v1.3-1990-10-01`, local), and MAME leaves the infrared input unconnected. The extended ROM's "CDTV
  JoyMouse" (inside playerprefs.library) and `cdtv.ihandler` turn what arrives into input events. What the 6500/1
  sends for each remote key (raw key codes for Play, Stop and the like, the pad's moves in its mouse and joystick
  modes) is documented nowhere to hand: modelling it means running that pre-production program on a 6502 with the
  remote's infrared protocol (also undocumented here), or a listing of the codes from a real CDTV. Left open.
- Turrican, Team Yankee, the Lemmings disc and Barney Bear Goes to School (39 CD audio tracks, played at full volume
  through the DAC and muted between them) boot from Redump's CHDs.

### The A570

The A570 (1992, first called the A690) is the CDTV on an A500's expansion port: the **CD drive** setting (Expansions,
A500 and A500 Plus; preset "Amiga 500 with the A570") fits it. It is the CDTV's DMAC, TPI and single-speed drive
(`cores/amiga/cdtv.*`, the same code) with its own ROM, 391298-01, which is the CDTV's extended ROM 2.30 (`amiga.a570`,
or the CDTV 2.30's two chips `amiga.a570_hi` and `amiga.a570_lo`; cdtv.device 35.14 with the A570's own `a690`
module), at 0xF00000, where Kickstart 1.3 finds and starts it. Its bookmark memory is two 2 KB EEPROMs at 0xDC8000, one
on each byte lane, of which the window reaches 1 KB each (MAME's `bus/amiga/cpuslot/a570.cpp`, GPL-2.0-or-later, the
reference): 2 KB, kept between sessions as `A570-nvram`. None of the CDTV's own parts come with it (the 1 MB Agnus,
the clock). Not modelled: its socket for 2 MB of RAM (the Fast RAM setting stands in) and its SCSI module. Turrican
boots from its CDTV disc on an A500 with it (`[amigacdtv]`).

### vAmigaTS as a regression suite

vAmigaTS (GPL-3.0, local only: `VITRINE_VAMIGATS`, else `tests/data/local/amiga/vAmigaTS`, else the references beside
the work trees, section 4) has, for each test, an ADF that boots on Kickstart 1.3, a RetroShell script and vAmiga's
own picture of the result (`.raw`: 716 x 285 RGB from hires column 4 x 0x31 and the end of vertical blanking, the
cutout vAmiga's `RegressionTester` dumps; its author checked them against the real machines' photographs, the `.JPG`
beside them). `vamigats_tests.cpp` follows each script as far as Vitrine can: the machine (`A500_OCS_1MB` is Vitrine's
A500 with the A501; `A500_ECS_1MB`, vAmiga's A500 with the 1 MB ECS Agnus, is Vitrine's A2000, the same Agnus and
Denise on the A2000's board, with its clock), DF0 alone, the waits (PAL frames), a script's own cutout; a script with
anything else (a 68010, NTSC, collision settings, the joystick, the A500 Plus and A1200 schemes) is skipped. The
picture is compared pixel for pixel with the reference, the colours as a partition (vAmiga's regression palette is its
adjusted "colour" one, Vitrine's the plain RGB): each reference colour must be one Vitrine colour and the other way
round.

- `[amigats]`: a sample, run with the Amiga tests.
- `[amigats][.slow]`, "the whole suite": every script (or a folder of them, `VITRINE_VAMIGATS_ONLY=Agnus/Copper`), the
  ones that differ listed, the totals given; hours in a debug build.

First run (2026-12-22, a debug build, the scripts that name their own ADF, all of them `A500_ECS_1MB`): **385 the
same, 31 different** (the shared-ADF `_ocs`/`_ecs` scripts were found only after it). The differences, not yet looked
into: Denise's BPLCON1 overscan tests (26 or 27 pixels each, an edge of the cutout), BPLCON0 `modes2b/2c/3c` and
`invplanes1`, `Denise/Misc/Overscan/overscan2`, Copper `copbpl2` and `copbpl2h`, the POTGO tests `potgo0` to `potgo7`
(what sits in the ports: Vitrine has a mouse in port 1 and a joystick in port 2), `Misc/Init/Registers/showcia2` and
`showocs` (power-on register contents), Paula's `dmatim2` and `dmatim6`, and the drive's `step4`. Some will be the
A2000 standing in for the ECS A500, some Vitrine's own vAmiga patches (programmed blanking, the overlay), some real.

### The Action Replay

Built 2026-12-29 (`action_replay.*`), after Jakub Bednarski's `ActionReplay3.v` of the first Minimig (GPL-3.0-or-later,
commit b2b4ac9113). WinUAE's is GPL-2.0-only and was not read; MAME's is marked as not working. The setting **Cartridge**
(A500, A500 Plus and A2000; preset "Amiga 500 with an Action Replay") fits the **MK III** (firmware
`amiga.action_replay3`: 3.17, or 3.09) or the **MK II** (`amiga.action_replay2`: 2.14, 2.12 or 2.05). The **Freeze**
control is its button (Page Down by default, as on the C64).

- **The map:** at 0x400000 while the cartridge shows: its ROM from 0x400004 (a 128 KB one twice), 64 KB of RAM at
  0x440000 (mirrored to 0x47FFFF), and at 0x44F000 the last value written to each custom register, by the processor or
  the Copper. Read, 0x400000 and 0x400002 say why it interrupted: 0 the button, 1 a breakpoint, 3 a reset. Written,
  0x400001 sets the mode (bit 1: breakpoints) and says that the ROM is done; 0x400006 gives the chip RAM back.
- **It interrupts at level 7** for its button, at the first access to address 8 after a reset (Kickstart 1.3 and 2.04
  write there first, and the ROM knows them by where they did), and when a program below 0x400 reads CIA-A's port A,
  which is what its breakpoints do. As the processor takes the interrupt, the ROM lies over the bottom 512 KB for
  reading, so the vector is the ROM's own; writing still reaches the chip RAM.
- **It hides** once the ROM has said that it is done and the program is outside it.
- **A RESET instruction doesn't reset it:** the ROM executes one itself while it looks for expansion boards. The machine's
  own reset and the power do.
- In vAmiga it is a table of plain functions (`Memory::vitrineCartridge`) that the processor's accesses ask first; one test
  of a pointer when none is fitted. Paula's interrupt level goes through `vitrineIpl`, which gives 7 while it asks.

Tried with the real ROMs: freezing at the Kickstart screen and in a program and going back, twice over, both cartridges;
disassembly, registers, memory, the picture command (`P`), a breakpoint (`BS`, "Breakpoint raised at address"); Kickstart
1.3 and 2.04 (MK III). Our own cartridge ROM is in `tests/roms/amiga/replay.asm`.

Not there: the MK I (64 KB; how it is wired isn't known), the Action Replay 1200, the A2000 version's different case
(electrically taken as the same), the slow-motion knob. Loading a frozen program back from disk (`SA`, `LA`) is untried.

**States replay exactly with sound and the mouse** (found with the CDTV, true of every model): vAmiga's control port
measured the first mouse movement after a load from where the mouse had gone since, and a load reset the samplers and
filters the snapshot had restored; both are patched. vAmiga's idle fast path (no filtering while the output buffer's
last sample is silent) is off, since Vitrine empties that buffer after a load.
### WHDLoad packs

The hard disk slot (DH0) also takes a **WHDLoad pack**, a game installed to run from a hard disk, as users have them:
an LHA archive (`.lha`, `.lzh`, unpacked in memory by lhasa, `external/lhasa`) or a zip (its files kept together as one
medium by `merge_files`). `cores/amiga/whdload.*` makes it into an FFS hard disk:

- the pack's files as they are, `C/WHDLoad`, and in `Devs/Kickstarts` the Kickstart images WHDLoad's Kickstart
  emulation asks for (`kick33180.A500`, `kick34005.A500`, `kick40063.A600`, from the firmware the core already knows)
  with their relocation tables (`.RTB`);
- an `S/startup-sequence` that changes to the slave's folder and starts WHDLoad with it. The slave is the one the
  pack's icon names (`SLAVE=`); the icon's other tool types that are WHDLoad options (`PRELOAD`, `CUSTOM1=`...) are
  passed on, anything else (NewIcons data) is not. Without an icon: the first slave, with `Preload`.

WHDLoad itself and the relocation tables are the user's files: WHDLoad's licence allows no redistribution, and
`skick346.lha`'s only unchanged. They are optional firmware: `amiga.whdload` (C/WHDLoad from `WHDLoad_usr.lha`,
whdload.de; WHDLoad 20.1's SHA-1 is known, another version can be chosen as an override) and `amiga.whdload_rtb12`,
`_rtb13`, `_rtb31` (Aminet `util/boot/skick346.lha`). WHDLoad needs Kickstart 2.04 or later: a pack in a machine with
1.2 or 1.3 is refused with that message. The **Fast RAM** setting (off, 1 to 8 MB) gives WHDLoad room to preload.

The disk is the same bytes every time: files go on in path order and vAmiga's file system dates its blocks 1990-01-01
(a Vitrine patch; it used the computer's clock). Tested: Lemmings (LHA), Datastorm and Pinball Dreams (zip) boot to the
game on an A600 with 2 MB of Fast RAM (`[amigawhd]`). Datastorm, whose IPF hangs (below), runs this way.

### The 14 GB WHDLoad image and its WHD: volume (backlog 35)

Checked 2026-12-22 by reading the image's blocks (read only) with a small script: its RDB (255 heads, 63 sectors,
1827 cylinders) holds three **PFS3** partitions (`PFS\3`), not FFS:

| Device | Volume | Size | Contents |
|---|---|---|---|
| DH0 (bootable) | Workbench | 259 MB | Workbench 3.1 with NewIcons, DOpus, ToolsDaemon and the like; `WHDScripts` (empty) |
| DH1 | Work | 5977 MB | AmigaE, Desperado, Games, Modules, Samples, Songs, TheRippersKit |
| DH2 | WHDLoad | 8080 MB | the installed games: `0-9`, `A` to `Z`, `AGA`, `CD32`, `CDTV`, `Demos`, `Foreign` |

The only use of `WHD:` anywhere on DH0 (every file under 64 KB, six folders deep: scripts, icons, prefs) is one line
of `S:startup-sequence` (not the user-startup, which is empty), just before LoadWB:

    Assign >NIL: BD: WHD:BattleDuel/BattleDuel

and **BattleDuel is on none of the three partitions** (checked two folders deep on each: DH2's `B` holds BattleBound,
BattleChess and the rest, not BattleDuel). So no assign to one of the image's own partitions would satisfy it: the
line is left over from the image's original WinUAE setup, where `WHD:` was a host folder holding that one game (its
`S:ExtractGames` also names a `DH3:`, another device of that setup). Nothing else needs `WHD:`: the games on the
WHDLoad partition are started from their icons there. Pressing Cancel on the "Please insert volume WHD:" requester
boots on to the Workbench, as backlog 30 found, and loses nothing.

**Decided 2026-12-22: 3**, with an option, off by default, to write to the image too ("Changes to a large hard disk",
above). The options as they were put:


1. **Nothing** (as it was): Cancel once per boot. Since a streamed image was never written, editing
   the startup-sequence in the machine doesn't last beyond the session or a state.
2. **A second disk named WHD** on DH1 to DH3 (works today): any HDF with a partition whose volume is `WHD` and a
   `BattleDuel/BattleDuel` folder.
3. **Changes to a streamed image kept beside it** (a write overlay, e.g. `<image>.vtd`, of the pages written), so the
   user can edit the line out once. General and useful for every large image, but it makes the medium's content
   depend on a second file, which movies and the sampled identity must then include.
4. **A host folder as a drive**, as WinUAE's directory hard drive. vAmiga has no such handler: WinUAE's is a DOS
   packet handler in 68000 code that traps into the emulator for every packet (`filesys.cpp`, GPL-2.0, not portable),
   and vAmiga's hard drive controller only reads and writes blocks (its boot ROM loads file systems from the RDB). Two
   ways:
   - **a folder copied into an FFS volume when it goes in**, as WHDLoad packs are (`whdload.cpp`, with vAmiga's
     `FileSystem`): small work (a directory medium in `read_media_files` and the media bay, the volume named after the
     folder, a size limit, changes not written back), deterministic (the disk is the folder's bytes), and enough for
     a folder of a few games;
   - **a live handler**: Vitrine's own 68000 handler in the controller's ROM, talking DOS packets to the host through
     a register page (as the CDTV's DMAC is reached), with the host folder's state and every open file in the
     savestate. Feasible in vAmiga's design but a large job, and the movie's determinism would rest on the folder
     never changing.

   The first is the one to build when the user wants it.

Open items:
- ~~Exec and trace hooks~~ (done 2026-12-21: a step hook in vAmiga's Moira feeds Lua's exec hook and the trace logger;
  the step hook with the stack pointer and the interrupts taken, as the jukebox's ripper uses, done 2026-12-22: Moira
  marks where it takes an interrupt, and the next instruction, the handler's first, comes with `interrupt` set; the
  stack pointer is A7, the supervisor's in a handler).
- ~~**The A1000**~~ (done 2026-12-22, below).
- **AGA:** vAmiga's Lisa is marked partial, its 68020 is table-timed; no AGA regression media yet (vAmigaTS's AGA
  tests are the candidate). The A1200's IDE is vAmiga's generic controller (upstream 6.0b2 has native ATA). The CD32
  and CDTV need Vitrine's own CD hardware ([research/amiga-expansion.md](research/amiga-expansion.md)).
- ~~Other disk formats~~ (done 2026-12-22: EXE and IMG in the floppy drives; vAmiga's IMG is 720 KB only).
- **IPF:** weak bits (the extended ADF can't carry them), and **Datastorm** (SPS 1555): its loader reads its tracks
  cleanly but keeps re-reading cylinder 1 and recalibrating, the same from a plain ADF of its sectors, so the cause is
  not the IPF conversion.
- **Hard disks:** a disk over 128 MB would be left out of vAmiga's snapshot, so a state
  could not restore it; every savestate and rewind point carries the whole disk, which is costly for large disks.
- ~~**vAmigaTS** as a regression suite~~ (2026-12-22: `src/cores/amiga/tests/vamigats_tests.cpp`, below).
- **WHDLoad:** packs with several slaves start the one their icon names; options are passed on only from that icon. A
  pack's disk is built again whenever it goes in, and a savestate carries it whole like any hard disk.
- **Peripherals** (research 2026-12-20, decided later): the CD32 pad, the four-player parallel adapter, two- and
  three-button sticks, more hard disks, a null-modem link; see the backlog. The Action Replay done 2026-12-29. The A570 done
  2026-12-22 (above); the CDTV's remote is still open (its section).
- **Borders** (2026-12-22): the core's cosmetic setting "Borders" (Show, the default, or Crop). With Crop the core
  reports the frame's display window beside its picture (`VideoView::used`, from vAmiga's
  `DeniseDebugger::vitrineViewPort`) and `host::PictureCrop` shows the smallest area of the picture's own shape round
  it, so bezels fit as before. It widens at once and moves in after 50 steady frames. The frame itself stays 768x574,
  so states, movies and dumps are the same either way. As in BizHawk, a dump records the core's whole frame; Vitrine's
  "Crop the borders" in the Recording settings (off by default) fixes the dump to the crop in force as it starts
  (`vitrine-cli --dump-crop WxH+X+Y`). A programmed beam (productivity) is always shown whole.

## 1. The machines

(All of these are built, and the CDTV.)

| Model | Year | CPU | Chipset | Kickstart | Notes |
|---|---|---|---|---|---|
| A1000 | 1985 | 68000, 7.09 MHz PAL / 7.16 MHz NTSC | OCS | 1.0-1.3 loaded from disk into the WCS (256 KB "writable control store"); a boot ROM | 256 KB chip RAM |
| A500 | 1987 | 68000 | OCS (8370/8371 Agnus) | 1.2, 1.3 | 512 KB chip; the A501 trapdoor 512 KB "slow" RAM; ECS Agnus 8372A on later boards |
| A2000 | 1987 | 68000 | OCS, later ECS | 1.2, 1.3, 2.04 | Zorro II slots, the CPU slot |
| A500+ | 1991 | 68000 | ECS (8375 Agnus, 8373 Denise) | 2.04 | 1 MB chip; the RTC |
| A600 | 1992 | 68000 | ECS | 2.05 | Gayle (IDE, PCMCIA) |
| A3000, A3000T | 1990-91 | 68030 and 68882, 25 MHz (16 MHz at first) | ECS | 1.4 boot ROM with SuperKickstart, 2.04, 3.1 | Fat Gary, Ramsey, SCSI, Amber |
| A1200, A4000, CD32 | 1992-93 | 68EC020 / 68030 / 68040 | AGA (Alice, Lisa) | 3.0 / 3.1 | later; AGA is not in vAmiga |

**Order:** the A500 (OCS, Kickstart 1.3) first, as almost every game and demo targets it; then the A1000, A2000,
A500+ and A600 (ECS); AGA later, from MAME's BSD-3 `amigaaga.cpp` and the AGA documentation.

## 2. The hardware

- **68000**, clocked at half the colour clock's double (7.09379 MHz PAL); every chip-RAM and custom-register access
  takes a bus slot that Agnus may give to DMA instead, so the CPU waits.
- **Agnus**: the beam counter, the DMA slot allocation per colour clock (refresh, disk, audio, sprites, bitplanes,
  copper, blitter, CPU), the **Copper** (WAIT/MOVE/SKIP), the **Blitter** (area mode with minterms, shifts, masks,
  fill; line mode), chip RAM addressing (512 KB OCS, 1 MB/2 MB ECS).
- **Denise**: bitplanes (1-6 planes, lores/hires, EHB, HAM6, dual playfield), 8 sprites with attached mode, priority,
  collision detection, the palette (32 entries of 12 bits), scrolling, data fetch timing, ECS's superhires and
  productivity modes.
- **Paula**: 4 audio channels with DMA (8-bit samples, per-channel period and volume, modulation), the floppy disk
  controller (MFM by DMA, the sync word), the UART, the interrupt controller (INTENA/INTREQ to IPL levels), the
  potentiometer counters.
- **CIAs** (two 8520s): timers, the 24-bit TOD (binary, not BCD as the 6526), the keyboard's serial port, the drive
  control lines, the parallel port, the overlay and LED bits.
- **Gary** (address decoding, the bus timeout), the **RTC** (A500+, A2000, A3000), slow RAM, Zorro II, Gayle (A600).
- **Floppy drives**: 3.5-inch DD, 300 rpm, MFM tracks read and written by Paula's DMA; ADF images, plus extended ADF,
  and the copy-protected formats (IPF is out: the CAPS library's licence does not fit).
- **Keyboard** (6570 MCU, a serial protocol through CIA-A), **mouse** and **joysticks** (quadrature counters in
  Denise's JOYxDAT, buttons on CIA-A and Paula's POT lines).
- **Video output**: PAL 312/313 lines (interlace: long and short frames), NTSC 262/263, 227.5 colour clocks a line.

## 3. Sources and their licences

| Source | Covers | Licence | Use |
|---|---|---|---|
| **vAmiga** core (`Core/`, Dirk W. Hoffmann) | the whole OCS/ECS machine: Agnus with the copper, blitter and DMA sequencer, Denise, Paula (audio, disk, UART), the CIAs, memory, Zorro, the drives, keyboard, mouse, joysticks, media formats | **MPL-2.0** (the app around it is GPL-3.0-or-later) | **the primary source.** MPL-2.0 is GPL-compatible (its "Secondary Licenses" clause; no file is marked incompatible). Ported files keep their MPL-2.0 notice and SPDX `MPL-2.0`, with `Derived from:` and `Modifications:` lines; MPL's file-level terms mean our changes to those files stay under MPL-2.0 too |
| **Moira** (Dirk W. Hoffmann) | 68000 to 68040, cycle-exact on the 68000, verified against MAME, Musashi, UAE and the SingleStepTests suite | **MIT** | **the CPU.** Vendored under `src/devices/cpu/m68000/` |
| MAME `src/mame/amiga/` (`amiga_v.cpp`, `amiga_m.cpp`, `paula.cpp`, `paulafdc.cpp`, `agnus_copper.cpp`, `amigaaga.cpp`, `akiko.cpp`) | the machines, AGA, CD32 | BSD-3-Clause (`amiga.cpp` GPL-2.0-or-later; `gayle.cpp` GPL-2.0-or-later) | portable; AGA and CD32 later |
| **WinUAE / UAE** (Toni Wilen, Bernd Schmidt) | the reference Amiga emulator | **GPL-2.0, no "or later"** (the files name no version; the repository's `COPYING` is GPL v2) | **not portable** (rule 3). Its binary can be run as a behavioural reference; its source is not read for porting |
| FS-UAE, libretro-uae, Hatari's CPU (WinUAE's) | | GPL-2.0 | not portable, as WinUAE |
| **vAmigaTS** | about 700 test programs (ADFs) with reference pictures from real A500s and A1000s: Agnus DMA, copper, blitter, Denise, sprites, CIAs, Paula, CPU timing | GPL-3.0 | **test data** (local only, not committed): the accuracy suite |
| **SingleStepTests m68000** (in Moira's `Tests/ThirdParty`) | 260,000 recorded 68000 instructions: registers, memory, cycles and every bus access | MIT | the CPU's test data (local) |
| *Amiga Hardware Reference Manual* (3rd ed.), *M68000 User's Manual* | the chips' registers and timing; the CPU's timing | documentation | the primary references |

## 4. What is to hand (local)

- **References:** `G:\Repos\vitrine-wt\tools\newcores\ref\amiga\`: `vAmiga/` (whole repository), `Moira/` (with its
  tests and the SingleStepTests data), `vAmigaTS/` (the test ADFs and reference pictures), `WinUAE/` (reference only,
  see above), `mame/` (MAME's driver files and software lists).
- **Firmware:** `tests/data/local/firmware/amiga/`, MAME's split sets: `a1000_*` (the boot ROM), `a500_*` (Kickstart
  1.2 `315093-01`, 1.3 `315093-02`, 2.04 `390979-01`, 3.1 `kick40063`, the Logica diagnostic), `a2000_*`, `a500p_*`,
  `a600_*` (2.05), `a1200_*`, `a3000_*`, `a4000_*`, `cd32_*`, `cdtv_*`.
- **Media:** `tests/data/local/amiga/tosec/Commodore/Amiga/`: Workbench (every release) and Emerald Mine. More games
  are fetched one by one from TOSEC's 17 GB `[ADF]` set as the work needs them.

## 5. Design in Vitrine

- **vAmiga vendored** (`src/cores/amiga/vamiga/`, written by `tools/vamiga/vendor_vamiga.py`): `Core/` less
  RetroShell, the remote servers and the headless app, with a short list of edits (that folder's README). It is built
  as `vitrine_vamiga` at the compiler's default warning level, its include folders marked SYSTEM.
- **The machine** (`machine.h`/`machine.cpp`): one `vamiga::Emulator` whose thread is never launched; the main Amiga
  is configured, powered on and run one frame at a time with `Amiga::computeFrame()`, which returns at Agnus's
  vertical sync. Only this file includes vAmiga's headers.
- **The core** (`amiga_core.cpp`): settings, firmware, controls, the floppy queues, savestates and the debug services.
  Vitrine's files are named `amiga_core.*` and `amiga_keyboard.*` because Windows file names ignore case and vAmiga
  includes `"Amiga.h"` and `"Keyboard.h"`.
- **Picture:** vAmiga's texture (super-hires texels) cut to 768x287 hires pixels from 24 pixels before the end of
  horizontal blanking, two rows a line (an interlaced picture's fields on alternate rows); vAmiga's RGB palette with
  each nibble repeated (0x5A -> 0x55AA). The CRT's look is Vitrine's monitor model's.
- **Sound:** vAmiga's audio stream at 48 kHz, drained each frame, with no adaptive sample rate (it follows the wall
  clock); its initial half-full cushion of silence is emptied.
- **NTSC's picture** (2026-12-29) is the 243 lines between its own blankings (line 20 to 262), drawn on the same 4:3 screen as PAL's 287.
  A short frame's missing last line is black.
- **Frame rate:** the colour clock over the frame: PAL 3,546,895 / (313 x 227) = 49.92 Hz, NTSC 59.83 Hz.
- **Determinism:** vAmiga's power-on RAM pattern is all zeroes, its random numbers are seeded from the DMA clock,
  warp and run-ahead are off.

## 6. Phases

1. **A0: Moira** in `devices/cpu/m68000/` with the SingleStepTests suite as Catch2 tests (registers, memory, cycles).
2. **A1: the A500 boots Kickstart 1.3** to the insert-disk picture: memory and Gary, the CIAs, Agnus's beam and DMA,
   the Copper, Denise's bitplanes and palette, Paula's interrupts.
3. **A2: floppies**: Paula's disk DMA, the drive mechanics, ADF read and write; Workbench 1.3 boots.
4. **A3: the Blitter, sprites, audio**, keyboard, mouse and joysticks; games from TOSEC.
5. **A4: vAmigaTS** as a regression suite (pictures compared with the real A500's).
6. **A5: the A1000, A2000, A500+ and A600** (ECS Agnus and Denise, 1 MB chip RAM, the RTC, Gayle).
7. **A6 (later): AGA** (A1200, A4000, CD32) from MAME's BSD-3 code and the AGA documentation; 68020/030 in Moira.

## 7. Open questions

- AROS's free Kickstart replacement (AROS Public License, MPL-1.1-based) as bundled firmware: a separate file, not
  linked, but its licence needs checking before anything ships.
- Copy-protected originals: extended ADF covers most; IPF needs a licence-clean decoder.
