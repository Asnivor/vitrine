# Jupiter Cantab Jupiter Ace (`jupace`)

**Status:** built and working. Every model boots to its FORTH prompt on the local firmware; a line typed on the
keyboard is answered (`6 7 * .` prints `42`, then `OK`); tapes load through the ROM (accelerated by default,
the same memory as a real-time load), `.tap`, WAV and CSW; a `.ace` snapshot loads as a medium and its game can
be started from the snapshot's input buffer; the speaker is synthesised through `StereoSynth`; savestates,
the debug services and the `[allcores]` tests pass. The **Deep Thought disk interface** is an optional sync
setting: with its DOS ROM the patched machine runs Jeff Shepherd's DOS (XFORMAT formats a blank `.dti` disk,
DSAVE/CAT/DLOAD work, a saved word survives a reset and runs from disk, the changed disk is written back as
`.dti` and into savestates; drive activity, drive light and the catalogue in DiskInfo and `vitrine-cli
disk-info` are there). The speech add-on is there as an optional setting but untested against real speech
software. Open items at the end.

## The machines

The Jupiter Ace was Jupiter Cantab's 1982 Z80 home computer: it ran FORTH instead of BASIC, which is what its
manual teaches. It was sold in one form, as a **"3K"** machine — 1K of user RAM plus the 2K of video and
character RAM the display reads — with RAM packs plugging into the back. It was a British machine, so there is
no 60 Hz model (MAME has one too); its signal is 50 Hz.

| `model` | RAM | Notes |
|---|---|---|
| `Ace` (default) | 1K user + 2K video/char | the machine as sold; software in the archives marked `[3K]` |
| `Ace16K` | 19K | the usual 16K RAM pack; most archive software marked `[19K]`, and what `.ace` snapshots need |
| `Ace32K` | 35K | a 32K pack |
| `Ace48K` | 51K | a 48K pack, the largest the address space takes |

`.ace` snapshots cover `&2000-&7FFF`, so they need the 16K model or larger; inserting one on the 3K machine is
refused with a message, as MAME refuses it.

## The hardware as emulated

- **The Z80** at 3.25 MHz (the 6.5 MHz dot clock halved), Vitrine's own T-state-stepped Z80; no wait states
  (MAME's driver has none either: the ULA takes its video fetches from the RAM between the CPU's cycles, and
  the "back door" addresses are about which of the two ports' timing the ULA honours, not a CPU stall).
- **The memory map**, with the mirrors MAME has:
  - `&0000-&1FFF` the 8K ROM (Ace FORTH, the character set the ROM copies into RAM at boot, the tape routines).
  - `&2000-&27FF` the 1K video RAM, mirrored over `&400`. `&2000-&23FF` is the manual's "front door" and
    `&2400-&27FF` its "back door"; the CPU reads and writes it either way (the FORTH input buffer lives in it:
    chapter 24 says so, and the ROM would not run otherwise).
  - `&2800-&2FFF` the 1K character generator RAM, mirrored over `&400`, likewise with two doors. **Write only**:
    a read floats high (`&FF`). The manual (chapter 24, exercise 2) is explicit ("you can't read back from this
    RAM: you can only write to it"), which is why saving the character set means copying it out first.
  - `&3000-&3FFF` the 1K of user RAM, mirrored over `&C00`: the system variables at `&3C00`, the dictionary from
    `&3C40`, the stacks at the top.
  - `&4000-&FFFF` the RAM pack; unmapped (reads `&FF`, writes ignored) above the pack's size.
- **The display**: the ULA reads the video RAM's 32 x 24 character codes and the character RAM's 8-byte
  patterns and shifts them out, black and white, in a 256 x 192 window 40 dots from the left and 56 lines down
  of its 336 x 304 picture. A character code's bit 7 inverts it. The ROM's frame interrupt is asserted for the
  eight lines after the visible picture (`&1915`-style timings from MAME's `set_irq`/`clear_irq` scanlines
  31*8 and 32*8), which is how FORTH's clock (`FRAMES`, 50ths of a second) counts.
- **The picture** goes through `devices::CrtMonitor` (its TV profile): 416 dots a line, 312 lines a field, a
  line sync 31 dots wide, a four-line field sync, the picture 56 dots after the line sync and 8 lines after the
  field sync, a 4:3 raster with a TV's overscan. `VideoView::rows_per_line` is 2 (the monitor draws two buffer
  rows a scanline) and `virtual_height` gives the 4:3 aspect.
- **Port &FE** (the ULA): eight keyboard rows, one per address line A8-A15 pulled low, five keys on bits 0-4
  (active low); bit 5 low while the EAR socket's signal is high; bits 6 and 7 float high. A read pushes the
  loudspeaker's cone in and a write pushes it out (chapter 23) — BEEP is the CPU reading and writing the port
  in turn — so the speaker is a one-bit line into `StereoSynth` (bit 3 of a write is the MIC socket's output).
- **Port &01**: a joystick interface's four directions and fire (active high), as MAME maps it. The Ace had none
  as standard; it is there for the add-on.
- **The speech add-on** (`speech` sync setting, off by default): an 8255 at `&41-&47` with an SP0256-AL2 on
  port B (bits 0-5 the allophone, bit 6 `_ALD`, `SBY` back on bit 0), as the Ace's speech board was. The chip is
  `devices::Sp0256Clocked`, clocked at 3.12 MHz like the CPC's SSA-1.

## The Deep Thought disk interface

The optional `deepthought` sync setting fits J. Shepherd and S. Leask's Deep Thought board (the schematic dated
21 June 1986): an **MC6821 PIA** for the drive's control and status lines and an **MC6850 ACIA** for the data,
driving a Shugart 5.25" drive at 300 rpm with no disk controller chip. The same chips are the shared
`devices::Mc6821` and `devices::Mc6850`. It was adapted from Elektor's "Floppy disk interface for the Junior"
(November 1982), with the FM-like recording's bit values reversed.

- **The DOS ROM** (`jupace.dos`, 4K) is mapped read-only at `&F000-&FFFF` when fitted, overlaying the top 4K
  of a RAM pack. The standard Ace ROM is patched in the core's copy exactly as the Jupiter Ace Archive's boot
  ROM comparison has it: `&002F-&0031` `22 18 3C` (`LD (RAMTOP),HL`) becomes `C3 15 F8` (`JP &F815`, the
  DOS's Setup through its jump table, which reserves `&200` bytes above the top of RAM for the catalogue and
  drive number), and `&0096-&0097` `00 00` (QUIT's link field) becomes `FD FF` (the DOS's first word at
  `&FFFD`, DLOAD). The rest of the first word search then walks from DLOAD through the DOS's FORTH words into
  the Ace ROM.
- **Port decoding, from the schematic**: the Z80's I/O cycle (its `/M1` excluded) drives the chips' `E` input,
  and address line **A5 is wired to both chips' R/W pins** instead of `/RD` and `/WR`, so writes use A5=0 and
  reads A5=1: the DOS's PIA addresses are `&09/&0B/&0D/&0F` (and `&29` for reads) and its ACIA addresses
  `&01/&03` (writes) and `&21/&23` (reads). The ACIA is selected when `A0=1`, `A3=0`, `A4=0`, `A6=0`, with
  `A1` its register select (0 status/control, 1 data); the PIA when `A0=1`, `A3=1`, `A4=0`, `A6=0`, with
  `A1`/`A2` its RS0/RS1 selects (0 port A data or DDR, 1 CRA, 2 port B data or DDR, 3 CRB). `A7` and the high
  address byte are not decoded (the usual Z80 port mirrors).
- **The PIA lines**, as in the schematic:
  - port A inputs: PA0 the drive's `/INDEX` (idle high, low once a revolution), PA1 `/TRACK0` (low at track 0),
    PA2 `/WRITE PROTECT` (low when the disk is protected);
  - port A outputs: PA3 `WRITE ENABLE` (low), PA4 `DIRECTION` (1 towards track 0, 0 away), PA5 `STEP` (a low
    pulse; the falling edge steps), PA6 `MOTOR ON` (low);
  - port B outputs: PB0 side select (low for side 1), PB1-PB4 `/DS1`-`/DS4` (low; the core has one drive on
    DS1). The DOS's `DRIVE` word builds the byte `~((side) | (1 << (drive + 1)))`.
- **The ACIA**: configured with control `&1C` (8 data bits, odd parity, one stop bit, counter divide /1) and
  clocked at 125 kbit/s. The core drives `Mc6850::receive_bit` with the disk's serial bits and lets the DOS
  poll RDRF/TDRE and the error bits. The transmitter is modelled as a holding register and an 11-bit shifter
  (start, 8 data bits LSB first, odd parity, stop), so `TDRE` paces the DOS's writes with the same double
  buffering the chip has.
- **The recording and the drive**: 300 rpm at 3.25 MHz is a 200 ms revolution = 650,000 T-states = 25,000
  bit slots of 8 us (26 T-states) at 125 kbit/s. A bit is recorded in the FM-like scheme with the values
  reversed: a flux reversal alone is a 1, a reversal and a mid-bit reversal a 0 (the 4 us cells); the DOS
  leaves 2 ms of idle clock pulses after the index before its 8 x `FF` and `2A` header, then the data and an
  8-bit sum, then 1 ms more of idle before releasing write enable. The core stores each track as its 25,000
  decoded serial bits plus which slots the read separator is clocked over, and feeds the ACIA bits only there
  (an unwritten part of a track has no flux transitions and so no clock). The 4 us flux cells themselves are
  not simulated: the `.dti` format stores the decoded UART bytes and the DOS only ever sees the ACIA.
- **The disk media and services**: the `disk` media slot takes `.dti` images; `DeepThoughtMedium` holds the
  tracks, `DeepThought` the PIA, ACIA, drive mechanics and the running write/read, and a state carries the
  written tracks. DriveActivity reports one `5.25inch` drive (motor, disk, steps, bumps), DriveLight says
  "Disk" while its motor runs, DiskInfo reports the geometry and the DOS catalogue (files, DICT or address,
  bytes free), and `vitrine-cli disk-info` reads a `.dti`'s catalogue too.

## References and licences

- The **Users Manual** (Jupiter Cantab, 1982; the local scan): chapters 2-3 (the keyboard, ENTER, loading),
  12 (the character set and graphics), 14 (SAVE/LOAD/BSAVE/BLOAD and the tape files), 23 (the ports, the
  speaker, the EAR/MIC wiring) and 24 (the memory map, the two doors and the write-only character RAM).
- **MAME's `jupace.cpp`** (BSD-3-Clause, copyright-holders Curt Corder and Robbbert): the memory map and its
  mirrors, the video generator's geometry, the port &FE wiring, the RAM sizes, the `.ace` snapshot decoder and
  the interrupt's scanlines. Ported: the maps and the snapshot decoder (`licenses/MAME-jupace-BSD-3-Clause.txt`,
  `THIRD-PARTY-NOTICES.md`).
- **MAME's `ace_tap.cpp`** (BSD-3-Clause, copyright-holder Wilbert Pol): the `.tap` blocks and their waveform
  (the pilot, sync, bit and end-mark sample counts), ported to `jupace_tape.cpp`.
- **The Deep Thought interface**: the board's schematic and the MC6821 and MC6850 data sheets (local
  `docs/dt/DeepThoughtSchematic/`), Jeff Shepherd's DOS disassembly and the Jupiter Ace Archive's hardware
  page (`acedos-dt_rom.html`, `hardware_DeepThought.html`), the boot ROM comparison (`bootrom-compare.png`),
  Elektor's November 1982 "Floppy disk interface for the Junior" for the recording scheme, and Simon Owen's
  `deepthought/dti.txt` for the `.dti` format. The `.dti` reader and writer were written from those facts;
  no code from its `extract.py` was used. The MC6821 and MC6850 models are the shared devices (the MC6850
  from beebjit, see its README).
- The loader acceleration was designed from the ROM itself: the loader at `&18A7`, `&1911`'s two-edge wait
  (its `RET NC` falls through into `&1915` again), `&18FC`'s eight-bit shift with its `LD L,1` sentinel and
  `&1915`'s 59 T-state poll loop were read off the ROM and checked with a small harness before the accelerator
  was written.
- Shared parts reused: `devices/cpu/z80`, `devices/sound/beeper` (`OneBitBeeper`),
  `devices/sound/synth` (`StereoSynth`), `devices/sound/sp0256` (`Sp0256Clocked`),
  `devices/storage/tape` (the deck, WAV and CSW), `devices/video/crt_monitor`.

## Firmware

| File | SHA-1 | Size | Contents |
|---|---|---|---|
| `jupace_rom-a.z1` | `8fa97eb71e5dd17c7d190c6587ee3840f839347c` | 4096 | the first half of the 8K ROM |
| `jupace_rom-b.z2` | `98c5d4bcd74bcf014268cf4c00b2007ea5cc21f3` | 4096 | the second half |
| `jupace_sp0256-al2.ic1` | `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc` | 2048 | the speech chip's allophone ROM (optional) |
| `jupace_dos_4.bin` | `53ddcced6ae2feafd687a3b55864726656b71412` | 4096 | the Deep Thought DOS ROM (optional) |

Declared as `jupace.rom-a`, `jupace.rom-b` (required), `jupace.sp0256` (the speech add-on) and `jupace.dos`
(the Deep Thought DOS, needed only when `deepthought` is fitted). The firmware lives in
`tests/data/local/firmware/jupace/` and is never committed. The Deep Thought boot ROM is not asked for: the
patched boot ROM is the standard ROM with the two patches applied when the interface is fitted.

## Controls

- **The keyboard**: 40 keys, named `Key A`…`Key Z`, `Key 0`…`Key 9`, `Key Shift`, `Key Symbol Shift`,
  `Key Enter`, `Key Space`, with the machine's legends on the on-screen keyboard (`.osk.jupace`): the symbol
  shift legends in red at each key's top right, the shifted words (DELETE LINE, CAPS LOCK, INVERSE VIDEO,
  GRAPHICS, DELETE and the four cursor keys) printed on the case above the number keys. `SHIFT` and
  `SYMBOL SHIFT` are sticky.
- **`default_bindings()`**: the letters and digits to their keys, Left/Right Shift to `Key Shift`, Left/Right
  Ctrl to `Key Symbol Shift`, Return and Keypad Enter to `Key Enter`, Space to `Key Space`.
- **Tape**: `Play Tape`, `Stop Tape`, `Rewind Tape`, `Next Tape Block`, `Previous Tape Block`.
- **`P1 Up/Down/Left/Right/Fire`**: the joystick interface.
- `Reset` and `Power`.

## Settings

Sync (they change emulation, fixed per instance): `model`, `accelerate` (the tape loader's acceleration, on by
default), `speech` (the SP0256-AL2 board, off by default), `deepthought` (the Deep Thought disk interface and
its DOS ROM, off by default). Cosmetic: `beeper_volume`.

## Media

- **`tape`** (slot 0): `.tap` (the Ace's own format: blocks of a two-byte length and that many bytes, plus a
  checksum byte in data blocks), WAV and CSW (the tape framework's readers). The tape is played as a signal
  through the ROM's loader, as on the machine: the user starts it with Play Tape (the Ace has no motor line).
  Recording is also hand-started: insert a blank tape or use the deck's Record Tape control, press Record Tape
  together with Play, run `SAVE hi`, stop the deck, and write the resulting CSW back through the media bay.
- **`snapshot`** (slot 1, applied at once): `.ace` (MAME's quickload format: `&2000-&7FFF` run-length
  compressed, then an end marker). The image is applied a second after it is inserted, as MAME's quickload
  does, so the ROM has booted; the CPU registers are patched from the image's register area when its memory-size
  word looks like a real machine's, as MAME decides it. Most of TOSEC's Ace software is `.ace`.
- **`disk`** (slot 2, only when `deepthought` is fitted): `.dti`, Simon Owen's Deep Thought disk image: an
  "H2G2" header (tracks per side, sides, track block size), then per track a flags byte, the used data length,
  and the decoded UART bytes padded to the track block size ("typically 2304"). No `.dti` images are public;
  `blank_dti()` makes an empty 40-track, one-side, 2304-byte-block disk and the DOS's `2048 40 xformat` writes
  the catalogue on tracks 0 and 1. The disk has a write-protect tab and write-back: `MediaBay::written` returns
  the image as `.dti` when the DOS has written to it. The tracks the machine wrote, together with the PIA,
  ACIA and drive state, are in savestates (the image itself is not).

The loader acceleration: the ROM reads each tape bit as one whole period of the signal, counted by polling
port `&FE` every 59 T-states from a wait routine at `&1915`. While the loader waits there, the tape is moved on
to just before the edge it would have waited for, and B is given the count the polls would have reached, so the
bit is still measured from the waveform with the same count. Accelerated and real-time loads leave the same
memory (a test asserts it over the dictionary, the screen and the system variables).

## Tests and results

`src/cores/jupace/tests/jupace_tests.cpp` and `src/cores/jupace/tests/jupace_disk_tests.cpp`, tag `[jupace]`
(local-file tests say "(local)" and skip when the files are absent). Twenty-one cases; 19 running and 2
skipped for the absent local TOSEC tapes, 652 assertions passing (2026-12-14). The original fifteen cases:

- every model boots to a cursor, and `6 7 * .` typed through the controller's buttons prints `42` and `OK`;
- the picture: a solid character window in the border, through the CRT monitor (the test fills the video RAM
  with inverse spaces and checks the white window's box);
- the video RAM, the character RAM (write only) and the RAM pack's mirrors and top;
- determinism: save at frame 70, replay, digests match; the state round-trips;
- `LOAD divn` from a TOSEC `.tap` prints `Dict: divn` and `OK` and the dictionary grows;
- an accelerated and a real-time load of the same tape leave the same memory;
- `0 0 BLOAD SCREEN` loads a TOSEC tape's 768-byte screen file into the video RAM (the bytes match the file) and
  the picture changes;
- `LOAD divn` from a TOSEC `.wav` recording;
- a `.ace` snapshot loads a game (Flutterer), shows the snapshot's screen and starts the game with the snapshot's
  "go"; the 3K machine refuses the image;
- the keyboard's four rows, key for key, and every key is a control; the speech add-on is off by default, fits
  when asked, and its status line reads standby;
- `BEEP` makes the speaker sound (non-zero samples through the synthesiser);
- the tape panel's list: the `.tap`'s header block starts a program (`Program: divn`) and its data block belongs
  to it.

The Deep Thought cases (six cases, 353 assertions, all passing):

- the interface is off by default (two media slots, no DriveActivity or DiskInfo); fitted, the boot ROM patches
  and the DOS ROM at `&F000` are in the map, there are three slots with `disk` taking `.dti`;
- XFORMAT on a blank 40-track image writes the catalogue of 40 tracks of 2048 bytes (77824 bytes free), and CAT
  prints `bytes free`;
- DSAVE of a defined word (`: hi 42 . ;`), CAT listing it (`hi 0013 dict`, `012800 bytes free`), reset, DLOAD
  and running `hi` prints `42 OK`; the written image comes out of `MediaBay::written` as `.dti`, its catalogue
  has the file, its bytes read back identically, and it loads in a fresh session;
- DriveActivity (one 5.25" drive, motor on during CAT, steps, disk present), DriveLight ("Disk" while busy),
  DiskInfo (catalogue, DICT detail, bytes free, live head and motor) and the write-protect tab: a protected
  format is refused with "Disk is write protected" and leaves the disk unchanged;
- with the interface fitted, save at frame 70, replay to 100 and state round-trip match the digest; the written
  tracks come back from a state loaded over a fresh session with the same blank image and CAT/DLOAD work again;
- the `.dti` format round-trips (both track-block layouts accepted by the reader), a synthetic DOS catalogue
  parses, and bad signatures or truncated images are refused.

`vitrine-cli disk-info` on a formatted `.dti` prints its Deep Thought DOS geometry, `40 tracks of 2048 bytes per
track`, `free 75776 bytes` and the file with its `DICT` detail.

The `[allcores]` debugger test (1551 assertions) and the `[osk]` on-screen keyboard test (2066 assertions) pass
with the core added.

Pictures looked at: the boot cursor, `6 7 * .` answered with `42  OK` at the top of the screen with the cursor
in the input buffer at the bottom, an all-`A` screen filling the 32 x 24 window, a BLOADed TOSEC screen, and the
Flutterer game running after `go`, all in a black border on a 4:3 raster. For the disk interface, a scripted
`vitrine-cli` run typed XFORMAT, defined and DSAVED `hi`, CATed the disk, reset, DLOADed and ran `hi`: a
screenshot of the CAT shows `cat / hi 0013 dict / 012800 bytes free / OK`, and the CLI's PNG dump from the
saved state shows `hi 42 OK` with the cursor in the input buffer on the black border. The CLI's PNG dumps of a
CRT-monitor core are twice as tall as they should be (the dump does not apply `rows_per_line`; the GUI does),
so the pictures were reviewed with the duplicate rows removed; see the open items.

## Open items

- **The speech add-on is untested against real speech software.** It constructs, clocks and its status line
  works; no Ace speech program was found in the local media to check the sound against (the archive's speech
  software is thin). The allophone's volume is the chip's own; there is no per-add-on volume setting.
- **The `.ace` register area's heuristics** are MAME's: a game with rubbish there boots the ROM normally and
  only the memory is replaced. Some archives may need a different memory-size word.
- **The CLI's PNG dump** is two rows for one scanline for every CRT-monitor core: `av_dump` does not apply
  `VideoView::rows_per_line`. The picture is right in the GUI and in the ffmpeg dumps (which carry the SAR); the
  PNGs are squashed. Fixing it is in `src/host/avdump`, shared by every core, so it was left alone.
- **A 60 Hz model**: the Ace was British and there is none in MAME or the manual.
- **The tape recorder's motor**: the Ace has no motor control line, so the deck is started by hand (Play Tape),
  as the manual tells the user to start the recorder.
- **Deep Thought disk interface**: emulated and tested end to end against its own DOS (XFORMAT, DSAVE, CAT,
  reset, DLOAD and run, write-back and savestates), but no real `.dti` disk images or original Deep Thought
  disks are public, so it has not been checked against a dump from a real drive. Remaining limits:
  - one 5.25" drive on `/DS1`, sides 0 and 1, at exactly 300 rpm (200 ms = 650,000 T-states); the motor speed
    has no tolerance and the unused PIA/ACIA lines and interrupts are not wired (the DOS polls);
  - the `.dti` reader accepts both the track-block-with-header layout and the header-followed-by-data-area
    layout, and the writer writes the former; two-sided files use the side-major order the format note
    describes ("cyl 0 head 0, cyl 1 head 0, ..."), unverified against a real two-sided dump;
  - `.dti` flags for parity/framing and block checksum errors are preserved on untouched tracks but reading a
    flagged track does not inject the error in the ACIA;
  - the recording is modelled at the ACIA's 8 us serial bits (25,000 per revolution), not the 4 us flux cells,
    because `.dti` stores decoded bytes; flux-level images are not read.
- The graphics characters printed on the digit keys (the 2x2 block patterns) are not drawn on the on-screen
  keyboard, only the symbol-shift legends and the shifted words.

## Decisions

1. **Video RAM is readable, character RAM is not.** Chapter 24 of the manual says the character RAM can only be
   written, and says nothing of the kind about the video RAM; the FORTH input buffer ("the pad") lives in the
   video RAM and the ROM reads it, so a write-only video RAM would not run FORTH at all. The brief's "which the
   CPU can only write" is taken to mean the character RAM. Tested.
2. **No CPU wait on the video RAM.** MAME's driver has none (the ULA fetches between cycles), and the brief
   asks for MAME's behaviour; the two doors differ in which port the ULA's timing favours, which does not stall
   the CPU in this model.
3. **The picture is drawn a scanline at a time.** The ULA's fetches happen as each line is displayed, so a write
   during a line shows on the next one, as on the machine; MAME draws the whole frame at its end.
4. **Models are the RAM packs.** The Ace's only variants were its RAM packs, so `model` selects the pack (and
   with it the top of the dictionary), rather than a separate RAM setting that could contradict the model.
5. **`.ace` needs a 16K machine.** The image covers `&2000-&7FFF`; on the 3K machine it is refused with a
   message, as MAME refuses it. Games marked `[3K]` run on the 16K model, which is what the archives' `.ace`
   files were made for.
6. **The snapshot is applied a second after insertion**, MAME's quickload delay, so the ROM has booted before
   the image lands; the pending image and its time are in the savestate so a replay applies it at the same frame.
7. **The speech chip is an add-on, off by default**, with the allophone ROM optional: without the setting the
   core needs no more than the two ROM halves.
8. **The loader acceleration keeps the ROM's counts.** The tape is moved on and B is given the polls it would
   have done, so the ROM's own threshold decides every bit; nothing is decoded by the emulator. Off, the tape
   plays in real time.
9. **The `.tap` reader is MAME's waveform.** The brief names `ace_tap.cpp`; its blocks and periods are ported
   with MAME's notice, and the (undocumented) checksum byte of a data block is kept in the block's payload.

10. **The Deep Thought disk is its own device, not a shared floppy controller.** The board has no FDC: it is an
    MC6821 PIA and an MC6850 ACIA driving a 5.25" drive, and its `.dti` image holds the ACIA's decoded UART
    bytes rather than sectors or MFM. The core reuses the shared MC6821 and MC6850 and keeps the drive and
    medium in `deep_thought.cpp`/`dti.cpp`. A track is 25,000 8 us NRZ bit slots (one 300 rpm revolution at
    3.25 MHz) plus a mask of where the read separator is clocked; the 4 us FM flux cells are not modelled
    because neither the DOS nor `.dti` can observe them.
11. **Port decode follows the schematic, including A5 as R/W.** The board does not use the Z80's /RD and /WR:
    A5 is wired to the chips' R/W, which is why the DOS reads at `&21`/`&23`/`&29` and writes at
    `&01`/`&03`/`&09...`. Only A0-A6 are decoded; the resulting mirrors are kept. The read/write direction
    checks use A5, so a mismatched access does nothing, as on the board.
12. **The boot ROM is patched when fitted; the DOS ROM overlays the pack.** The standard ROM's two patch sites
    get the archive's bytes at construction time, and `jupace.dos` is mapped at `&F000-&FFFF` (reads from the
    ROM, writes ignored, the top 4K of a 48K pack hidden); no separate boot ROM file is needed. The firmware
    is declared optional and is only required when `deepthought` is on.
13. **`.dti` layout and writing.** The reader accepts both the layout where `track_block_size` includes the
    three-byte track header (what the writer emits) and the layout where it is the data area after the header,
    chosen by the file size. Tracks loaded from an image place their frames 2 ms after the index (where the
    DOS puts them) when they fit, else at the index; decoding stops at the first idle after the block, the
    format's trimming rule. The written-back image uses the image's geometry header, and the blank helper
    makes a 40-track, one-side, 2304-byte-block disk.
