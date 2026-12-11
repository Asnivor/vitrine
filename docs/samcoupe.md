# The SAM Coupé: research and implementation plan

Status: **S0-S3 built, 2026-10-17** (see "Status" below); S4 onwards to come. The user asked for a SAM Coupé core:
our own, written for Vitrine, with other emulators used as references only. Its SAA 1099 sound must
match the AY's quality.

Everything downloaded for this (references, firmware, software, photographs) is local under
`tests/data/local/samcoupe/` and `tests/data/local/firmware/samcoupe/`, both gitignored. Nothing there
is committed.

## Status (started 2026-10-17, updated to 2026-11-02)

- **S0 (WD1772 and MGT images) done:** committed with the +D and DISCiPLE (24d5282, 298208e).
- **S1, the SAA 1099** (`devices/sound/saa1099`):
  - built and unit-tested;
  - checked against SAASound 3.5 on 11 register scripts (correlation 0.97-1.00, levels within
    2%; the device README has the table).
- **S2, the machine** (`cores/samcoupe`). ROM 3.1 boots to the start-up screen and SAM BASIC on
  the 256K, 512K and Élite. It has:
  - the ASIC: paging, external memory, contention, line and frame interrupts, the power-on delay;
  - modes 1-4 drawn cell by cell;
  - the SAA 1099 and the beeper;
  - the nine-row keyboard, the joysticks (SAM 1/2, Kempston), the MGT mouse, NMI, held Reset;
  - the on-screen keyboard;
  - a savestate test.
- **S3, the disks:**
  - two VL1772 drives;
  - MGT, SAD (plain and gzipped), SDF, TOSEC's SAM .dsk (MGT dumps) and EDSK;
  - Teledisk TD0, plain and LZHUF-compressed (shared, `formats/td0/`): both of TOSEC's TD0 demos tried
    decode to full SAM disks, as recorded;
  - SBT, a bootable file put on an MGT disk as `autoExec` from track 4 sector 1, as SAMdisk does;
  - the disk panel and `vitrine-cli disk-info` list the catalogue: SAMDOS (and MasterDOS) entries
    with their type, length, CODE address and BASIC start line, hidden and protected flags, and free
    space. The same reader gives the +D and DISCiPLE's G+DOS catalogue.
  - Manic Miner boots with F9 to its mode 4 title.
- **S4, tape:** the deck on EAR, the Tape slot (TAP/TZX/CSW/WAV/PZX), its controls and the tape
  panel's status, and auto play/stop by the ZX core's loader detection. The Prince of Persia cover
  demo (a SAM tape, local) loads from `LOAD ""`.
  - **Accelerate loaders** (sync setting, on): the ROM's edge loop (&2051, found by its bytes) is
    skipped to each edge. A pass is exactly 48 T there (ROM, interrupts off, one ASIC I/O), so C,
    R and the tape come out as the passes would leave them. The demo's first blocks load in 349
    frames instead of 1,392.
  - **Flash loading** (sync setting, off): at LDSTRT, a standard or turbo block of the type the ROM
    wants goes straight into memory, and the ROM leaves through LOADEXIT. A block of another type is
    passed over through LOADFAIL, as the ROM's own loop leaves it. The hooks are SimCoupe's byte
    patterns. All 26 of the demo's blocks load in under 500 frames, and the demo then runs the same
    as after a real-time load.
- **Auto-boot** (sync setting, on; the user, 2026-10-17): a disk in drive 1 at the start-up screen
  (put in then, or there at power-on or reset) boots by itself. F9 is pressed twice for the machine:
  the first press leaves the start-up screen, and BASIC keeps the second. The start-up screen is
  WTFK's return address on the stack, as SimCoupe finds it.
- **Drive sounds and the drive light** (DriveActivity, DriveLight).
- **Frontend:** the model picture, the white TV bezel and the SAM's on-screen keyboard are in.
- **The start-up screen's ragged right edge was a bug, now fixed** (the user, 2026-10-17; a real
  SAM in a repair video shows the stripes straight to about cell 43):
  - the ROM's line interrupt rewrites CLUT 0 (the paper and the border) every 11 lines. It then
    waits for HPEN to change before its OUT, so the change lands at the same raster position every
    time (the manual's LINIV note: "wait for a change at the HPEN port");
  - it skips that wait when KEYBOARD bit 5 (SPEN, the light pen) is high. We read SPEN as 1, as MAME
    does, so the OUT took the interrupt's latency, which wanders in 8 T steps;
  - fixes: SPEN reads 0 with no pen (the manual says "normally low", and SimCoupe agrees), bit 7 is
    the border's SOFF (SimCoupe), and HPEN steps at the start of the right border with the ASIC's
    line counter, not 64 T later with the raster (SimCoupe, MiSTer).
- **Open items:**
  - ~~**Debug services**~~ **done 2026-11-03:** `Debuggable`, `Disassembler`, `Tracer` and `ExecHooks` (exec, step
    and port-write hooks), as the CPC has them, so the GUI's CPU and trace windows and `--trace` work on the SAM.
  - **Plan exit tests (2026-10-30):** Batz'n'Ball (SAD) and the full Prince of Persia (DSK) boot by themselves and
    reach their title screens (`[samcoupe][local]`); the start-up screen's video digest is pinned
    (`[samcoupe][golden]`, `1717a6eae2a06669` after 300 frames on the bundled ROM 3.1, the same on MSVC and GCC).
    **Lemmings** (TOSEC's SDF, fetched 2026-10-30, local) stops at "19 Loading error": its layout reads correctly
    (track 0 side 0 two 512-byte sectors, every other track a 512-byte sector 1 and five 1K ones, interleaved), but
    by the SAM community's account that SDF, one of the only two ever released, lacks a track, and the game was
    later re-dumped as EDSK (not in the 2012 TOSEC set). **The EDSK** (World of SAM, worldofsam.org/node/347,
    fetched 2026-10-31 with the user's say-so, local in `tests/data/local/samcoupe/worldofsam/`) boots past the
    Psygnosis logo to the game's menu (`[samcoupe][local]`, 2000 frames).
  - **Mouse capture in the GUI (2026-10-30):** a click on the running picture gives the MGT mouse the host's
    (SDL's relative mode: hidden, held in the window); the menu, or anything that stops the machine, gives it
    back. For every machine with a relative mouse (the C64's 1351 too). Not yet tried by hand: clicks can't be
    driven in the automated runs.
  - **The accuracy pass (S6):** demos with mid-line effects, timing tests, comparison with SimCoupe's
    screen and register traces on the same input. Re-check the MAME-derived defaults (the SPEN bit was
    one).
  - **A light pen or gun (SPEN):** when one is added, the ROM's raster sync is skipped, as on the real
    machine.
  - **Peripherals (S7):** ~~the Dallas clock~~, ~~the printer to a file~~, the Blue Alpha sampler (an input),
    ~~the Atom IDE (HDF)~~, ~~the Atom Lite~~, ~~the VoiceBox~~, ~~MIDI out~~.
  - **MIDI out (2026-11-02):** a write to &FD sends a byte (320 us at 31.25 kbaud). The ASIC holds TXFMST
    (LPEN bit 1) from the write until 32 us after the MIDI-out interrupt, which is low in STATUS bit 4 for 16 us
    near the byte's end, on a 32-cycle grid (SimCoupe's timings, from Dave Laundon's measurements; read, not
    ported); a write while TXFMST is set is lost. The bytes, with their times, go out through `emu::MidiOut`:
    `vitrine-cli run --midi FILE` writes them as a Standard MIDI File (format 0, quarter-millisecond ticks), and
    in the GUI the setting "Record MIDI out" keeps each session's in `userdata/midi` (off by default: programs
    use the port's interrupt as a timer too). Real-time bytes are dropped. Test "SAM Coupe: MIDI out sends to the
    session's sink, timed by its interrupt". MIDI in (the network) is not modelled; VMPR bit 7 reads it idle.
  - **The printer (2026-10-31):** the sync setting "Printer" plugs one into printer port 1 (&E8), as SimCoupe's
    print buffer does: online and never busy (&E9 reads 0), taking the byte latched at &E8 as the strobe (bit 0 of
    &E9) rises. It is a sync setting because programs read its status; without it the port reads &FF (BUSY), as
    with nothing plugged in. What it prints goes out through the shared `emu::Printer` service: the GUI writes
    each session's print job to `userdata/printer/samcoupe-<date>-<time>.prn` as the machine first prints, and
    `vitrine-cli run --printer FILE` writes it headlessly. The frame redrawn after a rewind step doesn't print
    twice. Tested: a booted program printing "HI" and a return, waiting on BUSY.
  - **The Atom Lite (2026-10-31):** the sync setting "Drive 2" puts Edwin Blink's Atom Lite in the second bay in
    place of the floppy drive, at &F0-&F7 as SimCoupe wires it: &F5 latches an address (bits 0-2 the ATA register,
    bit 3 CS0 and bit 4 CS1, active low; &1D its own Dallas clock, a second DS17887), and &F6/&F7 read and write it.
    The card is an `devices/storage/ata` device (8-bit transfers, LBA and CHS) on an HDF or raw image in the new
    "Hard disk" slot; the machine's writes go to an overlay that states carry, and the card with them can be saved
    back. "Atom Lite boot ROM" (on by default) boots from the card through the Atom Lite's ROM (sam.atomlite, v2.2:
    sam.speccy.cz's file is SimCoupe's atomlite.rom); off, B-DOS boots from a floppy. Tested (local): the AL+ demo collection boots to
    its menu and loads Slow Motion from the card; the Atom Lite utility disk's diagnostic tool reads the card's
    registers. With it fitted, its "Hard disk" slot takes the place of the floppy "Drive 2" slot.
  - **The original Atom (2026-11-01):** "Drive 2"'s third choice, Edwin Blink's first interface, for an IDE hard
    disk, wired as SimCoupe's `Atom.cpp` has it. The same &F5 latch (bits 0-2 the register, bits 3 and 4 the chip
    selects, active low) with bit 5 the drive's /RESET: written low it resets the drive, and data writes are ignored
    until it is high again. The drive's 16 bits pass through two latches: reading &F6 reads the register, gives the
    high byte and keeps the low for &F7; writing &F6 keeps the high byte, and writing &F7 sends the word. So an Atom
    disk holds each pair of bytes the other way round from an Atom Lite's (SimCoupe's "byte-swapped" disks), and
    the drive stays in 16-bit transfers. No clock and no boot ROM: B-DOS (up to 1.5a, 1998, the Atom's) boots from
    a floppy. The same "Hard disk" slot. Tested: a booted program resets the drive, reads a sector through the
    latches and checks each word comes high byte first; determinism with it fitted. Not tried with B-DOS itself:
    the B-DOS disk here is the Atom Lite's build.
  - **The VoiceBox (2026-10-31):** the sync setting "VoiceBox" fits Blue Alpha's speech synthesiser at port &FF7F,
    as SimCoupe wires it (ahead of SAMVox's and Paula's &7F): an SP0256-AL2 on 3.12 MHz
    (`devices/sound/sp0256`, the CPC's chip and clocking), allophones written there, and a read giving Blue Alpha's
    signature &18 with bit 0 set while the chip can't take another. Needs the AL2 ROM (`sam.sp0256al2`, the CPC's
    file). Tested (local): a booted program saying "hello", and determinism.
  - **The Dallas clock (2026-10-31):** the sync setting "Dallas clock" (off by default) fits a DS17887
    (`devices/rtc/ds17887`, on the MC146818) at port &EF with &FE or &FF in the high byte, as SimCoupe wires it:
    &FEEF selects a register, &FFEF writes it, and a read gives the register selected. The SAMBUS clock keeps the
    other high bytes. It starts at 1990-01-01 00:00:00 and counts the machine's microseconds. Tested with a booted
    program showing the seconds' tens digit, and in the add-ons' determinism test.
  - **SAMVox and Paula (2026-10-30):** the setting "DAC at &7C" (None, SAMVox, Paula), as SimCoupe wires them:
    SAMVox's four 8-bit channels at &7C-&7F (&7C and &7E right, &7D and &7F left); Paula's two DACs at &7C and &7D,
    a byte's low nibble to the left and its high to the right. Two stereo DACs (`devices/sound/dac`), mixed, at
    "DAC volume". Tested with a square wave on SAMVox's &7D sounding on the left alone.
  - **The Quazar SID (2026-10-30):** the sync setting "Quazar SID" (None, MOS 6581, CSG 8580) fits the C64's sound
    chip (`devices/sound/sid`, libresidfp) at port &D4, the register in the port's high byte, clocked as a PAL C64's
    (985,248 Hz, as SimCoupe has it) and caught up to each write's cycle; "SID volume" sets its level in the mix,
    the same in both channels. Its samples queue for the frame's audio (the two counts can differ by one), and the
    chip, its clock and the queue are in the state. Tested with a booted program holding a note, and by the
    determinism check with it and the clock fitted.
  - **The SAMBUS clock (2026-10-30):** the sync setting "SAMBUS clock" (off by default): an MSM6242
    (`devices/rtc/msm6242`, from Oki's datasheet) at port &EF, the register in the port's top four bits, as MasterDOS
    reads it (the top bits of the byte read 0, as SimCoupe gives them). It starts at power on from 1990-01-01
    00:00:00, a Monday, and runs on the machine's time, so a recording reads the same clock on every run. Tested with
    a booted program showing the seconds' tens as the border's colour.
  - **The printer ports' DACs (2026-10-30):** the settings "Printer port 1" and "Printer port 2" (None, a mono
    DAC, or a stereo EDdac/SAMdac) and "DAC volume" (`devices/sound/dac`). SimCoupe's protocol: a mono DAC takes
    each byte written to the data port (&E8, &EA); a stereo one holds it, and sends it left when the control
    port's strobe (bit 0, &E9, &EB) is set and right when it is cleared. Cosmetic settings, as a DAC only makes
    sound; its levels are in the state. Tested with a booted program playing a square wave on the left.
  - **Jukebox (S8), done 2026-10-18:** SAM music in the single Jukebox core: VGM/VGZ with the SAA 1099 (played
    from its writes, with the SAA view and mix rows), E-Tracker modules (ZXTune port), ripping SAM games to VGM
    (`vitrine-cli jukebox rip game.dsk out.vgz --core samcoupe`). See `docs/jukebox.md` §7a.
  - **Known bad dump:** TOSEC's "Poker 18" (and the user's SAD of it): FILE2's sector chain stops at
    205 of 274 sectors, so FILE7's `LOAD "FILE2" CODE` gives "End of file" as on the machine.
    `LOAD "FILE6"` takes the intact FILE1 route instead.

## 1. Summary

The SAM Coupé is a Z80B machine with a Spectrum-like ASIC, so it fits Vitrine well. Much of it is
already here:

| Need | In Vitrine | Work |
|---|---|---|
| Z80B at 6 MHz | `devices/cpu/z80` (our Z80AOpt rewrite, `Z80<Link>`) | A new `Link` with the SAM's memory and I/O contention |
| Beeper, EAR/MIC | `devices/sound/beeper`, the band-limited synth | Wiring only |
| Tape (TAP, TZX, CSW, WAV, PZX), deck, auto play/stop | `devices/storage/tape` | The SAM ROM's loader to recognise: auto-play, acceleration, flash loading |
| Two 3.5" drives on VL1772 (WD1772) controllers | The **uncommitted +D/DISCiPLE WD1772** (`controllers/wd1772`, 1,018 lines with tests) and the **MGT sector format** | Finish and commit the WD1772 first. It serves the +D, the DISCiPLE and the SAM. |
| Disk images: MGT, SAD, EDSK, SDF, SBT | EDSK and flux formats exist. MGT is in the +D WIP. | SAD, SDF, SBT, and TD0 (TOSEC's demos are TD0) |
| The SAA 1099 | — | **New device** `devices/sound/saa1099/`, at the AY's standard (§5) |
| The ASIC: paging, 4 video modes, 128-colour palette, line interrupts, contention | — | **New**, in `cores/samcoupe/` |
| Media, states, movies, rewind, A/V dump, Lua/remote, jukebox, panels | Host, generic | The core implements the usual services |

**Recommendation:** first commit the WD1772 and MGT format (paused +D work, which the SAM needs
too). Then build the SAA 1099 as a standalone device with its own tests. Then the machine, in the
order of §8.

## 2. The machine

- **Made by** Miles Gordon Technology (MGT), Swansea, the makers of the +D and the DISCiPLE. It was
  released in December 1989 and discontinued in 1992, with about 12,000 sold. MGT went into
  receivership in June 1990.
- **SAM Computers Ltd** revived the machine. Then **West Coast Computers** (from November 1992) sold
  the **SAM Élite**:
  - 512K as standard;
  - a built-in parallel printer port;
  - standard 3.5" drives, as Citizen's slimline drives were no longer available;
  - drive 1 moved to the right-hand bay;
  - a lightly changed ROM, for the printer port.
- **ROM:** 32K, holding the boot code and SAM BASIC by Dr Andy Wright (derived from his Beta BASIC).
  MAME lists 14 versions, from 0.1 to 3.1. 3.0 was MGT's last official ROM; 3.1 is SimCoupe's
  built-in. **DOS loads from disk:** first SAMDOS, then MasterDOS (faster, more files, clock
  support). Later there were BDOS (for the Atom hard disk) and Pro-DOS (CP/M 2.2).
- **Spectrum compatibility** is a software emulator running on the SAM: 48K only, through mode 1 and
  extra wait states. Nothing in the hardware needs to model it.

## 3. The hardware

Sources:
- the SAM technical manual v3.0 (`tests/data/local/samcoupe/ref/sam-coupe_tech-man_v3-0.txt`);
- SimCoupe (`Base/SAM.h`, `SAMIO.*`, `Memory.*`, `CPU.*`);
- MAME's `samcoupe/samcoupe.cpp` and `bus/samcoupe/*`;
- the MiSTer core (`SAM-Coupe_MiSTer`, which claims "precise CPU and video timings").

### 3.1 Clocks and frame

- 24 MHz crystal. The CPU runs at **6 MHz**; the pixel clock is 12 MHz (mode 3's hi-res pixels) or
  6 MHz (the other modes).
- **A line is 384 T-states**: 48 cells of 8 T. **A frame is 312 lines, 119,808 T** (about 50.08 Hz).
- The screen is 256×192 (512×192 in mode 3), from line 68 (`TOP_BORDER_LINES`). There are 8-cell
  side borders, and the ASIC's line starts at the right-hand border.
- The frame interrupt is active for 128 T. **Line interrupt** (port 249, write): it fires at the start
  of the right-hand border of the line before the one written (0–191; 192–255 turn it off).
- At power-on the ASIC holds the CPU for about 49 ms (SimCoupe `CPU_CYCLES_ASIC_STARTUP` = 291,675 T).

### 3.2 Contention

These rules are what fidelity depends on.
- **RAM** (not ROM or external RAM): an access waits to the next slot.
  - In the main screen area of modes 2–4, the slots are 1 in 8 T-states.
  - Elsewhere, and in mode 1 everywhere, they are 1 in 4 T-states. Mode 1 also has 1-in-8 bands in
    the border, which keep Spectrum-speed software right.
  - SimCoupe builds three tables (mode 1, modes 2–4, 4T) with a `+4` T offset.
- **Turning the screen off** removes the screen-area penalty. This is possible in modes 3 and 4
  (BORDER bit 7, `SOFF`).
- **I/O to the ASIC's ports** (&F8–&FF) always waits for a 1-in-8 slot.
- Vitrine's Z80 already models BUSRQ/MEMRQ contention per M-cycle for the Spectrum. The SAM is a new
  contention table behind the same hooks.

### 3.3 Memory

- **Internal RAM:** 256K (16 pages of 16K), or 512K with the internal upgrade.
- **External RAM:** up to 4 MB in 1 MB packs. Pages are selected by **LEPR/HEPR** (ports &80/&81) when
  HMPR bit 7 is set.
- **ROM:** 32K, as ROM0 (16K) and ROM1 (16K).
- **LMPR** (250) maps sections A and B:
  - page bits 0–4;
  - bit 5 turns ROM0 off at &0000;
  - bit 6 puts ROM1 at &C000;
  - bit 7 write-protects section A.
- **HMPR** (251) maps sections C and D:
  - page bits 0–4;
  - bits 5–6 are mode 3's colour bits;
  - bit 7 selects external memory.
- **VMPR** (252):
  - page bits 0–4 (the screen's page);
  - bits 5–6 are the mode;
  - bit 7 is the MIDI input level on read.

### 3.4 Video

| Mode | Pixels | Colour | Memory | Layout |
|---|---|---|---|---|
| 1 | 256×192 | 1 bpp + attribute per 8×8 | 6.75K | The Spectrum's |
| 2 | 256×192 | 1 bpp + attribute per 8×1 | 12K | Linear; attributes at +&2000 |
| 3 | 512×192 | 2 bpp, 4 colours | 24K | Linear, 128 bytes a line |
| 4 | 256×192 | 4 bpp, 16 colours | 24K | Linear, 128 bytes a line |

- **Palette:** 128 colours (2 bits each of R, G, B and a half-bright bit). The **CLUT** has 16
  entries, written through port &F8 with the entry in the high byte. CLUT, mode and border changes
  mid-line are all visible, as the manual's line-interrupt tricks show; demos depend on them.
  Rendering must be per cell, like our ULA, not per line.
- **Border:** port 254, colour from bits 0–2 plus bit 5. The pen ports are &F8 (LPEN) and &1F8 (HPEN).
- **ATTR** (port 255) reads the attribute byte being displayed: a floating-bus equivalent.
- The framebuffer must be **768 px wide** (mode 3's resolution across the full border) and shown at
  a 59:48 pixel aspect. This is wider than the Spectrum's, so the host's video path must handle it.

### 3.5 Ports and devices

| Port | Device |
|---|---|
| &E0–&E7, &F0–&F7 | VL1772 on drive 1 / drive 2: A0–A1 select the register, A2 the side |
| &E8–&EB | Parallel printer 1 and 2 (data, status). DACs plug in here: EDdac, SAMdac, mono DAC |
| &EF | SAMBUS clock |
| &F8 / &1F8 | LPEN and HPEN (read); CLUT (write) |
| &F9 | STATUS (read): interrupt bits (line, mouse, MIDI in, frame, MIDI out) and keyboard bits 5–7. LINE (write) |
| &FA, &FB, &FC | LMPR, HMPR, VMPR |
| &FD | MIDI in/out, 31.25 kbaud, with interrupts on receive and on transmit done |
| &FE | Keyboard rows (A8–A15), EAR in, SPEN. Writes: border, MIC, beeper (bit 4), SOFF. **Mouse** when A8–A15 are all high |
| &FF / &1FF | ATTR (read); **SAA 1099** data (&FF) and address (&1FF) |
| &1F | Kempston (only with an interface) |
| &7C–&7F, &D0/&D4, &BD/&BF, &60 | Expansion: Blue Alpha sampler and VoiceBox, Quazar SID, SD IDE, Paula DAC |

- **Keyboard:** 9 rows. The extra row (F-keys, Cntrl, Edit, Inv, cursors) is read through STATUS bits
  5–7 and port 254. SAM joysticks map to keys 6–0 and 1–5, as on the +2.
- **Interrupts:** frame, line, MIDI in and MIDI out all go to IM 1. STATUS says which (active low).
- **SAA 1099:** an 8 MHz clock, two stereo outputs. The beeper mixes in.

## 4. Firmware and software (local only)

| File | SHA-1 | Status |
|---|---|---|
| `samcoupe.rom`: ROM v3.1 (MAME's `rom31.z5`) | `c86601633fb61a8c517f7657aad9af4e6870f2ee` | **Redistributable.** Dr Andy Wright gave permission (2006 and 2008 notices; Fedora packages it as `samcoupe-rom`; SimCoupe and MAME credit him) |
| ROM v3.0 (`rom30.z5`) | `d390f0be420dfb12b1e54a4f528b5055d7d97e2a` | Same permission. Not downloaded yet |
| `samdos2.sbt`: SAMDOS 2.2, bootable | `746dcbd74069eb67624de5eea590401eec9a93fe` | Shipped by SimCoupe. MGT's copyright; **permission not confirmed** |
| `atom.rom`, `atomlite.rom`: Atom hard-disk boot ROMs | `cd342579…`, `b2303b72…` | Shipped by SimCoupe. **Not confirmed** |

- **Firmware:** the files are in `tests/data/local/firmware/samcoupe/`. The ROM's permission would let
  it ship under `firmware/` with its permission recorded, like the other permitted ROMs. **That is for
  the user to decide;** until then it stays local.
- **Software:** TOSEC's "Sam Coupe (2012-04-23)" set on archive.org (326 MB) holds disks as DSK, SAD,
  SDF and TD0, plus a few TAPs. The whole zip fails to download (HTTP 500), but its files come out
  one at a time.
- **Taken so far** (`tests/data/local/samcoupe/tosec/`): Manic Miner, Prince of Persia, Batz'n'Ball,
  MasterDOS 2.1, E-Tracker, and a Prince of Persia demo tape.
- **Still wanted:**
  - demos (they exercise mid-line palette and SAA tricks);
  - the SAA test cases SAASound ships (`tests/SimCoupe dsk/testcases.dsk.gz`);
  - timing tests.

## 5. The SAA 1099 to the AY's standard

- **The chip:**
  - six square-wave tone channels (8-bit frequency, 3-bit octave);
  - two noise generators, each clocked from a fixed rate or from channel 0's or 3's tone;
  - two envelope generators (on channels 2 and 5), each with 8 shapes, 3- or 4-bit resolution, and
    an option to clock from channel 1's or 4's tone;
  - 4-bit left and right amplitude per channel;
  - SYNC and enable bits.
- **How it sounds:** amplitude is **not a DAC level.** The chip outputs at 8 MHz with pulse-width
  patterns per amplitude. SAASound's `tools/levels.py` records these patterns, **measured on real
  hardware**. The envelope also combines with tone in a non-obvious way.
  - MAME's `saa1099.cpp` is a simple level model.
  - SAASound (2018 onwards) follows the hardware: the DOSBox team's reverse-engineering, plus
    crowd-sourced comparisons with real chips.
- **Approach, as for the AY:**
  1. Step the chip at its internal rate (8 MHz / 256 for the tone counters, as MAME's divider).
  2. Send every change in the left/right output to the `StereoSynth` as a band-limited step, so
     nothing aliases and no oversampling filter is needed.
  3. Time is in host T-states. `update(t)` runs before each write; `end_frame()` closes the frame.
  4. The amplitude's pulse-width modulation is far above audio, so its *average* over a pattern is
     what's heard. Compute that from the measured patterns: a 16-level table per amplitude, with and
     without the envelope.
  5. Keep the patterns as data, with a `Derived from: SAASound tools/levels.py` note.
  6. Per-channel gain and mute, as `Ay3891x::set_channel_gain`, for the jukebox and the user's mixer.
- **Tests:**
  - Build SAASound locally (BSD-3-Clause, so it's fine as a test oracle). Compare our output with
    its output for register scripts covering:
    - every octave and frequency;
    - noise from each source;
    - every envelope shape, at 3 and 4 bits, clocked from tone or written;
    - SYNC, which a Fred magazine demo used for digital sound;
    - all-enable.
  - Pin digests of the outputs in Catch2.
  - Measure the steps' spectra the way the AY tests do.
- **Licences:** SAASound is BSD-3-Clause, MAME's `saa1099` BSD-3-Clause, MiSTer's `saa1099.sv`
  GPL-2.0-or-later. All are compatible. Our code is our own. Where a table or algorithm is taken,
  the file gets a `Derived from:` line and a THIRD-PARTY-NOTICES row.

## 6. What other emulators ship

### 6.1 Emulators surveyed

| | SimCoupe 1.2.13 (Simon Owen) | MAME `samcoupe` | MiSTer core (Sorgelig) |
|---|---|---|---|
| Licence | GPL-2.0-or-later (per file; `Events.*` SPDX GPL-2.0-or-later; `sp0256` BSD-3) | GPL-2.0+ (driver), BSD-3 (`saa1099`) | GPL-2.0-or-later |
| Contention | Full, per access, table-driven | **Not emulated** (its TODO) | Hardware-exact |
| SAA 1099 | SAASound | Its own simple model | Verilog, from SAASound and Miguel Angel Rodriguez Jodar's |
| ROMs | v3.1 built in; custom ROM; ROM writes; Atom Lite boot patches | v0.1–3.1, Atom boot | Its own BIOS |

### 6.2 Features each one ships

**SimCoupe** ships the most:
- RAM: 256/512K internal, plus 0–4 MB external.
- Disks:
  - two floppies (MGT, SAD, EDSK, SBT; real disks through `fdrawcmd`);
  - Atom and Atom Lite hard disks (HDF, or real CF and disks).
- Tape: through libspectrum, with turbo loading and **tape traps** (ROM hooks).
- Input: SAMBUS and Dallas clocks; mouse; Kempston, SAM joystick 1 and 2.
- Audio:
  - parallel ports 1/2: printer to file, mono DAC, EDdac/SAMdac stereo;
  - on port &7C: the Blue Alpha sampler, SAMVox, Paula;
  - Quazar SID (reSID, 6581/8580);
  - VoiceBox (SP0256);
  - MIDI out.
- Helpers:
  - fast boot (skips the memory test);
  - fast floppy;
  - auto-load media at the stripey screen;
  - boot from non-bootable disks (it substitutes SAMDOS);
  - CMOS or NMOS Z80.
- Tools: debugger, AVI/WAV/GIF/PNG capture, SSX screen dumps.

**MAME:**
- expansion slots: Blue Alpha sampler, Dallas clock, 1 MB pack, SAMBUS, SD IDE, SID 6581/8580,
  SPI, VoiceBox;
- drive bays: floppy, Atom;
- mouse port;
- TZX tapes.

**MiSTer:** SAA 1099, SID, a mouse, and turbo up to 24 MHz.

## 7. Vitrine's scope

The user's aim is longplays and fidelity, not TAS. What follows is in rough priority.

**In (core):**
- the models: **SAM Coupé 256K, SAM Coupé 512K, SAM Élite** (512K, printer port, drive 1 on the
  right);
- external RAM 0–4 MB as a sync setting;
- the ASIC, with exact contention and timing;
- mid-line video;
- the SAA 1099 and the beeper;
- two floppy drives;
- tape;
- keyboard, SAM joysticks and Kempston;
- the MGT mouse.

**In (Vitrine around it):**
- the launcher card and model picker (§9);
- the on-screen keyboard layout;
- the 3.5" drive sounds (already have them);
- disk and tape panels;
- the disk catalogue (SAMDOS/MasterDOS directory) in `disk-info`;
- the jukebox (§8, phase S8);
- A/V dumps, movies, states, rewind and Lua as for every core.

**Later (peripherals):**
- the clocks (SAMBUS, Dallas);
- the printer to a file;
- the DACs (EDdac/SAMdac on the printer port, Blue Alpha, SAMVox, Paula), needed for the SAM MOD
  players' music;
- the Quazar SID;
- the Atom/Atom Lite IDE disks (HDF);
- the VoiceBox;
- MIDI out.

**Out:**
- real floppy access;
- a debugger beyond Vitrine's existing tools;
- SimCoupe's "boot non-bootable disks" trick, unless SAMDOS's permission is confirmed (it injects
  SAMDOS).

**Determinism:** the RTCs must not read the wall clock. Their start time is a sync setting, saved in
movies and states, and defaults to a fixed date, like every RNG.

## 8. Phases

### S0. WD1772 and MGT format (shared)
- Finish the paused +D/DISCiPLE work's WD1772 and MGT sector format, strip its TEMP debug code, and
  commit. The loader-accelerator fix it was waiting on is today's Robocop fix.
- The VL1772-02 is a WD1772 clone. The SAM runs it at 8 MHz, so the controller needs its clock as a
  parameter (the +D's runs at 8 MHz too).

### S1. The SAA 1099 (`devices/sound/saa1099/`)
- Covers §5: the device, its README, and tests against SAASound.
- No machine is needed: a register-script harness renders WAVs to listen to.

### S2. The machine (`cores/samcoupe/`)
- `Z80<SamLink>` with the contention tables (§3.2).
- Paging, ROM, the ASIC's registers and the power-on delay.
- The renderer:
  - per cell, all four modes, mode 3 at 512 px;
  - CLUT, border, SOFF.
- Frame and line interrupts, STATUS, the 9-row keyboard, the beeper and the SAA.
- **Exit test:** the stripey boot screen, then BASIC's `©` prompt, with a pinned screen digest.
- The determinism test (save at N/2, reload, compare), as for every core.

### S3. Disks
- Two VL1772s and drives. Image formats MGT, SAD (v1, v2 gzip), EDSK, SDF, SBT, TD0.
- Disk panel; `disk-info` with the MGT directory; the SAMDOS-family catalogue.
- Booting with F9/`BOOT`, and auto-boot at the stripey screen.
- **Exit test:** Manic Miner, Batz'n'Ball and Prince of Persia boot and run to their title screens.
  Lemmings boots from its custom format.

### S4. Tape
- The deck, wired to EAR and MIC.
- Find the SAM ROM's edge loop for auto play/stop and the loader accelerator, which recognises loops
  by their shape.
  - **Found (ROM 3.1, &2051, SimCoupe's EDGLP):**
    `IN A,(&FE) : INC C : RET Z : XOR B : AND &40 : LD A,B : JR Z,&2051`.
  - The count is C, increasing, the IN at the loop's top, and B holds the last level.
  - Called from &2047 after a delay loop (`LD A,8 : DEC A : JR NZ`).
  - A pass is 47 T, which the ASIC's 1-in-8 I/O wait makes exactly 48.
  - The Spectrum's detector (INC B / RET Z first) won't match it. The SAM needs its own pattern.
    Better still, a shared accelerator taking the counter register as a parameter.
- Flash loading from ROM hooks, as SimCoupe's `LDSTRT`/`EDGLP` traps do, as a sync setting off by
  default (decision 11).

### S5. Input and frontend
- Joysticks, Kempston, the mouse (RDMSEL nibble protocol, its interrupt).
- The 768-px framebuffer and its aspect.
- Model photographs; the SAM's on-screen keyboard; core menu entries; drive LEDs and sounds.
- **A new TV bezel** (the user, 2026-10-17). The SAM shipped with no monitor and was used with a
  TV through SCART, so its bezel is a **white portable colour TV**, after the user's reference photo
  of a 1990s Philips portable:
  - a white case with softly rounded corners and a deep, square-ish surround;
  - a recessed, rounded tube;
  - a control strip under the screen, with:
    - a large round power button at the left;
    - small round buttons (menu, minus, plus);
    - the maker's badge at the centre, reading **VITRINE** in place of PHILIPS, as decision 6/12
      did for the other bezels;
    - a dark sensor window and a headphone socket at the right.
  - Drawn procedurally in `shaders/bezel.frag.hlsl` like the others, white to match the SAM. A
    reference photo isn't shipped.

### Input, as built (2026-10-17, at the user's request)

**The keyboard matrix:**
- nine rows: rows 0–7 by A8–A15 at &FE (bits 0–4) and STATUS &F9 (bits 5–7), and the ninth (CNTRL
  and the cursor keys) at &FFFE;
- the controls are named from the keycaps ("Key Symbol", "Key Cntrl", "Key Edit", "Key Inv", "Key F0"
  to "Key F9"...).

**The default bindings are positional:**
- SHIFT on both Shifts;
- SYMBOL on both Ctrls (the corners);
- CNTRL on Left Alt (beside SYMBOL, as Alt is beside Ctrl);
- EDIT on AltGr (right of the space bar);
- `=` and `"` on `[` and `]`, `;` and `:` on `;` and `'`, INV on `\`;
- the F-keys on the keypad, as SimCoupe and MAME do (Vitrine's hotkeys use the PC's F-keys).

**Joysticks:**
- The SAM's joystick port is wired into the matrix as the Spectrum's Sinclair Interface 2 is:
  - SAM joystick 1 is keys 6–0 (row 4: fire 0, up 9, down 8, right 7, left 6);
  - a second joystick on a splitter is keys 1–5 (row 3: left 1, right 2, down 3, up 4, fire 5).
- A Kempston interface (&1F, 000FUDLR) is an add-on for Spectrum games.
- Each of the two controllers ("P1 Up"...) is a sync setting: SAM joystick 1, SAM joystick 2,
  Kempston or none. The defaults are SAM 1 and SAM 2, as SimCoupe's.

**The on-screen keyboard** (shape `sam`):
- 72 keys as printed: cream keys, grey modifiers, the shifted symbol over the character;
- RETURN over two rows;
- a gap, then the F-keys and cursor block;
- two new general features of the on-screen keyboard came with it: a gap between keys (a KeyCap
  with no control) and a key in the keyboard's second colour (`KeyCap::modifier`).

**Done since:** the MGT mouse (&FFFE with A8–A15 high, a nibble protocol after its interrupt), the sync
setting "MGT mouse", with the host's mouse captured in the GUI (above).

### From the Wikipedia article (the user, 2026-10-17)

- **The drive bays.**
  - MGT's own pictures show one drive in the right-hand bay (as the prototypes had it), but a
    production Coupé with one drive has it on the left: drive 1.
  - The Élite moved drive 1 to the right.
  - The drives are Citizen slimline units with their own WD1772-02 each, so both can work at once (as
    built: a VL1772 per drive).
- **Reset spoils disks.** While RESET is held low the ASIC, which makes the 8 MHz clock, stops, and so
  do the drives' controllers. A disk being written can be spoiled.
  - **Not reproduced** (the user, 2026-10-17): the drives run on while Reset is held.
  - The Reset button is held for as long as it is pressed: the CPU waits, and the machine comes out
    of reset as the button is let go.
- **The rear panel's NMI button** (break): a controller button, "NMI", as built.
- **The joystick splitter flaw:** two joysticks on a splitter interfere with each other. The exact
  effect isn't documented. Find out (a schematic or a measurement) before modelling it; until then
  the two are independent.
- **Other ports, for S7:**
  - the light pen / light gun shares the 5-pin DIN with the stereo output (LPEN/HPEN are
    implemented);
  - MIDI in, out and through, and the MIDI network of up to 16 machines;
  - the SAMBUS (four devices on the Euroconnector, with its clock).
- **Not taken:** the article's "NRZ" encoding and "linear angular velocity". The SAM writes MFM at a
  constant angular velocity, as the PC and ST do, and the disk formats here assume that.

### Spectrum compatibility (the article; the user, 2026-10-17)

- **The SAM's Spectrum emulator** is software, 48K only. It uses a skeleton ROM supplied with it or a
  real Spectrum ROM loaded in. Nothing in the hardware is Spectrum-specific.
- **Mode 1's extra wait states** (the 1-in-8 bands in the border) bring the CPU near the Spectrum's
  speed. They are in the core's contention tables.
  - Check: run the SAM's Spectrum emulator and time a Spectrum program against the Spectrum core.
  - Spectrum tape loaders whose protection depends on exact timing failed on the real SAM, so they
    should fail here too. That is fidelity, not a bug.
- **128K programs** were converted by hand or by a patcher using the 1 MB expansion: software only.
  The core's external memory (0–4 MB) covers it.
- **The Messenger** (MGT):
  - It plugged into a Spectrum's expansion slot and the SAM's network (MIDI) port, and captured the
    Spectrum's state to a SAM disk, to run later in the SAM's Spectrum emulator without the
    Spectrum.
  - A de-bounced break (NMI) button card came with it, as the SAM's own was unsuitable.
  - Linking two running machines is out of scope. The Messenger's *product* is in reach: a tool
    that writes a Spectrum snapshot to an MGT disk in the Messenger's form, as
    `vitrine-cli snapshot-to-disk` does for the +3.
  - **The format, worked out** from worldofsam.org's `messenger.mgt` (local in
    `tests/data/local/samcoupe/messenger`, with the v1.1 instruction sheets) and its snapshot
    `ghost.P`:
    - **The file:** a 64K CODE file loaded at 65536 (SAM pages 3-6 hold the Spectrum's 0000-FFFF),
      run with `CALL 67821` (= 65536 + &08ED).
    - **The ROM area** is MGT's skeleton ROM, `zxrom.spx`: no Sinclair code.
      - &0000 `DI : JP &2350`, &0008 `JP &0053`, &0010 `JP &22C8`, filler elsewhere.
      - The Messenger's own code is patched into it.
    - **Capture** (&0066, the NMI): PUSH AF : JP &08B6.
      1. LMPR &23.
      2. Push R; its P/V flag holds IFF2.
      3. Save SP at &3CFE, then SP = &3CFE.
      4. Push I, HL, BC, DE, AF', HL', BC', DE', IX, IY (down to &3CEA).
      5. Page the SAM back (state at &0935-&093A) and RET.
    - **Restore** (&08ED):
      1. DI.
      2. Save the SAM's SP, VMPR and LMPR.
      3. VMPR 4 (the Spectrum screen in mode 1).
      4. Pop the registers from &3CEA.
      5. I, then IM 2 unless I is 0 or &3F (else IM 1).
      6. SP from &3CFE.
      7. LMPR &A3 (page 3 at 0000, write-protected), HMPR 5.
      8. Pop R; EI if IFF2 was set; pop AF; RET to the saved PC.
  - **The interface's schematic** ("Messenger Interface", BG002, 12 Nov 1991, © Sam Technology Ltd;
    the user's copy, local in `tests/data/local/samcoupe/messenger`). For reference only: the
    interface needs a running Spectrum on the other end, so it isn't built. What it confirms:
    - **Chips:** an 8K 2764 EPROM (Z3) and an 8K 6264 SRAM (Z2, enabled by A13), selected by a
      GAL16V8 (Z1).
    - **Paging in:** a 74LS27/74LS11 decoder makes ALL1 from an M1 fetch with A15-A8 low and A6, A5
      and A2 high. With the GAL's A1 and A0 that is the NMI vector, &0066. So the button (S1, on
      /NMI) pages it in at the NMI's first fetch, as the +D and Multiface do.
    - **Paging the Spectrum's ROM out:** /ROMCS (with the +2A/+3's /ROM1 and /ROM2 through J1 and
      diodes). An LED shows when it is paged in.
    - **The link:** TX drives the MIDI-out pair through 56R resistors. The SAM's MIDI out comes back
      through an optocoupler (Z4) to the GAL's /RX. The GAL bit-bangs the serial on D7 from I/O
      reads and writes.
  - **What Vitrine can do:** a tool turning a Spectrum .z80/.sna into a SAM disk that runs it on the
    SAM's own hardware.
    - The ROM area holds Sinclair's 48K ROM (Amstrad's permission: we ship it), not MGT's skeleton.
    - Our own restore stub uses the same layout.
    - A boot sector of our own lets it start with BOOT and needs no SAMDOS (not shipped).
    - A Messenger-compatible CODE file can be written beside it, for users with the Messenger
      software.
    - It also tests the mode 1 timing against the Spectrum core.
  - The core's NMI button is already clean (one latched edge a press), so the break card needs
    nothing.

### Modern hardware (sam.speccy.cz, the user, 2026-10-17)

The site lists hardware made since the SAM's day, and asks FPGA-core authors to support "SD/CF
interfaces, DA (audio) converters, SID soundchip, ROM and SRAM expansions, ZX Spectrum 128k hardware
ports". It gives no ports or registers. For S7:

| Hardware | What it is | Status here |
|---|---|---|
| Atom Lite+ (CF), and the diskless SAM with four CF slots | IDE/CF storage in the drive bays; a SAMDOS-compatible DOS (sam.speccy.cz/atomlite.html) | Atom Lite built (2026-10-31, one card, in drive 2's bay), the original Atom too (2026-11-01); the four-slot board not yet |
| Trinity (Quazar) | External SD storage and Ethernet (samcoupe.com/hardtrin.htm) | Candidate; needs its documentation |
| DivSD | Listed without detail | Find out what it is |
| DACs | EDdac/SAMdac on the printer port, Blue Alpha, SAMVox, Paula | Built: the printer-port DACs, SAMVox and Paula (the sync settings "Printer port 1", "Printer port 2" and "DAC at &7C"); Blue Alpha's sampler not yet |
| SID | Quazar's SID interface | Built (the sync setting "Quazar SID") |
| ROM and SRAM expansions | Replacement ROMs; external RAM | External RAM (0-4 MB) is in; a ROM is a firmware choice |
| "ZX Spectrum 128K hardware ports" | A request to FPGA authors (an AY at &FFFD/&BFFD, &7FFD paging), not period hardware | Only if real software needs it |
| HDMI interface | Video out | Nothing to emulate |

Also listed: esxDOS for the SAM (esxdos.samcoupe.cz), for when an SD/CF interface is built.

### S6. Accuracy pass
- Demos with mid-line effects, SAA tests on a real-machine reference where we can get one, and
  timing tests.
- Compare with SimCoupe's screen and register traces on the same input.

**Started 2026-12-11 (overnight).** SimCoupe 1.2.17 (Windows x64, run for comparison only; it boots a disk given
as a bare argument, not with `-disk1`) beside Vitrine's `client.screenshot` through `vitrine-cli run --script`:
- **The ROM's start-up screen** (its stripes are palette changes on line interrupts): the stripes and the text
  fall on the same lines in both (first stripe at 16.9% / 16.7% of the active height, the text at 76.2% / 75.7%).
- **Lyra 3 Megademo (1993, ESI; TOSEC)**: the intro's starfield, sprite letters and the line-interrupt band with
  its scroller match in position and colour. The emulators can't be run to the same frame by wall clock, so this
  is a visual check, not a frame-exact one.
- Still to do: a frame-exact comparison needs SimCoupe's state at a known frame (its debugger, or a build that
  dumps frames), which this pass did not have; then mid-line palette and mode changes (Surprise, ESI; Mega Demo,
  Daton: both fetched to `tests/data/local/samcoupe/demos`).

### S7. Peripherals (§7 "Later")
- One at a time, each in its own component folder:
  - the clocks first (MasterDOS uses them);
  - then the DACs and printer;
  - then the SID;
  - then the Atom IDE.

### S8. The jukebox
- The SAA isn't an AY, so `.ay` can't hold SAM music. The ripper's approach (watch the machine play,
  find PLAY/INIT) carries over, but the output is a register log: **VGM** (which has SAA 1099
  support), or a SAM savestate playlist.
- E-Tracker and SAM ProTracker modules could follow, as PT3 did.
- The jukebox is already music-format neutral at the top.

## 9. Images (the launcher and model picker)

Checked on Wikimedia Commons (from the Wikipedia article's files). The local copies are in
`tests/data/local/samcoupe/images/`.

| File | Author | Licence | Use |
|---|---|---|---|
| SAM_Coupé_(white_bg_and_shadow).jpg (2542×1345) | Simon Owen | CC BY-SA 3.0 | **The model picture**: a clean three-quarter top view, already on white |
| SAM_Coupé_-_side_(modified_bg_etc).jpg | Simon Owen | CC BY-SA 3.0 | An alternative angle |
| SAM_Coupé_rear.jpeg | StuartBrady | Public domain | The rear: ports, for docs |
| SAM_Messenger.jpeg | StuartBrady | Public domain | Docs |
| Hardware_palette_of_SAM_Coupé.png | StuartBrady | CC0 | A palette cross-check |
| Sam_mode_1.png, Sam_mode4_alt.png | 4throck | CC0 | Mode reference images |
| SAM_Coupé_-_box.jpg | Simon Owen | CC BY-SA 3.0 | Possible launcher art |
| Sam_coupe_bits_dec_05.jpg | Secretlondon | CC BY-SA 3.0 | Expansion card, docs |

- The startup-screen image on Wikipedia is not on Commons (a local, non-free upload), so it is
  **not used.**
- **For the Élite** no free photograph was found. The Coupé's picture stands in, as the 16K uses the
  48K's.
- Cut-outs follow `ui/models/README.md`. Each gets its source, author and licence there and a
  THIRD-PARTY-NOTICES row in the same commit.

## 10. Licences of the references

| Source | Licence | Use |
|---|---|---|
| SimCoupe (github.com/simonowen/simcoupe) | GPL-2.0-or-later (headers; repo LICENSE is GPL v2 text) | Reference. Anything ported gets `Derived from: SimCoupe Base/...` |
| SAASound (github.com/stripwax/SAASound) | BSD-3-Clause | Reference and test oracle. The level patterns are data |
| MAME `samcoupe`, `bus/samcoupe` | GPL-2.0+ | Reference |
| MAME `saa1099`, `sp0256` | BSD-3-Clause | Reference |
| MiSTer `SAM-Coupe_MiSTer` | GPL-2.0-or-later | Reference for exact timing |
| reSID (for the SID, later) | GPL-2.0-or-later | Compatible |
| SAM technical manual v3.0 | MGT documentation | Reference |

All of these are compatible with GPL-3.0-or-later. None is GPL-2.0-only.

## 11. Decisions (the user, 2026-10-17)

1. **ROM 3.1 ships in `firmware/`**, with its permission recorded. Andy Wright's permission (2006,
   2008) covers it. No source addresses MGT's own rights, but every other emulator ships it: SimCoupe
   builds it in, MAME lists it, and Fedora packages it as `samcoupe-rom`.
2. **SAMDOS 2.2 and the Atom ROMs stay local** (`tests/data/local/firmware/samcoupe/`). They are copied
   into the build folders' `userdata/firmware` for local testing, like the other local-only
   firmware. With no DOS shipped, Vitrine does not inject one into DOS-less disks.
3. **The models:** SAM Coupé 256K, SAM Coupé 512K and SAM Élite.
4. **S0 first:** finish and commit the +D/DISCiPLE work (its WD1772 and the MGT format), then go
   straight on to the SAM.
