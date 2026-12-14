# Jupiter Cantab Jupiter Ace (`jupace`)

**Status:** built and working. Every model boots to its FORTH prompt on the local firmware; a line typed on the
keyboard is answered (`6 7 * .` prints `42`, then `OK`); tapes load through the ROM (accelerated by default,
the same memory as a real-time load), `.tap`, WAV and CSW; a `.ace` snapshot loads as a medium and its game can
be started from the snapshot's input buffer; the speaker is synthesised through `StereoSynth`; savestates,
the debug services and the `[allcores]` tests pass. The speech add-on is there as an optional setting but
untested against real speech software. Open items at the end.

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

Declared as `jupace.rom-a`, `jupace.rom-b` (required) and `jupace.sp0256` (optional). The firmware lives in
`tests/data/local/firmware/jupace/` and is never committed. `jupace_dos_4.bin` (a Deep Thought disk interface
ROM) is not declared: MAME does not emulate that interface, so neither does this core.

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
default), `speech` (the SP0256-AL2 board, off by default). Cosmetic: `beeper_volume`.

## Media

- **`tape`** (slot 0): `.tap` (the Ace's own format: blocks of a two-byte length and that many bytes, plus a
  checksum byte in data blocks), WAV and CSW (the tape framework's readers). The tape is played as a signal
  through the ROM's loader, as on the machine: the user starts it with Play Tape (the Ace has no motor line).
- **`snapshot`** (slot 1, applied at once): `.ace` (MAME's quickload format: `&2000-&7FFF` run-length
  compressed, then an end marker). The image is applied a second after it is inserted, as MAME's quickload
  does, so the ROM has booted; the CPU registers are patched from the image's register area when its memory-size
  word looks like a real machine's, as MAME decides it. Most of TOSEC's Ace software is `.ace`.

The loader acceleration: the ROM reads each tape bit as one whole period of the signal, counted by polling
port `&FE` every 59 T-states from a wait routine at `&1915`. While the loader waits there, the tape is moved on
to just before the edge it would have waited for, and B is given the count the polls would have reached, so the
bit is still measured from the waveform with the same count. Accelerated and real-time loads leave the same
memory (a test asserts it over the dictionary, the screen and the system variables).

## Tests and results

`src/cores/jupace/tests/jupace_tests.cpp`, tag `[jupace]` (local-file tests say "(local)" and skip when the
files are absent). Fifteen cases, 307 assertions, all passing (2026-12-14):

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

The `[allcores]` debugger test and the `[osk]` on-screen keyboard test pass with the core added.

Pictures looked at: the boot cursor, `6 7 * .` answered with `42  OK` at the top of the screen with the cursor
in the input buffer at the bottom, an all-`A` screen filling the 32 x 24 window, a BLOADed TOSEC screen, and the
Flutterer game running after `go`, all in a black border on a 4:3 raster. The CLI's PNG dumps of a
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
- **Deep Thought disk interface** (`jupace_dos_4.bin`): not emulated (MAME does not either). Everything needed to
  build it is now local, in `G:\Repos\vitrine-wt\tools\newcores\ref\jupace\` (2026-12-14):
  - the hardware: an MC6821 PIA and an MC6850 ACIA driving a Shugart 5.25" drive directly (no disk controller
    chip), adapted from Elektor's "Floppy disk interface for the Junior" (November 1982; `docs/Elektor-[pages-31-42].pdf`),
    with the board's schematic and both chips' data sheets (`docs/dt/DeepThoughtSchematic/`);
  - the DOS (Jeff Shepherd's, 4K at &F000) and its commented disassembly (`docs/acedos-dt_rom.html`: the jump table
    at &F800, DLOAD, DSAVE, DBSAVE, DBLOAD, CAT, XFORMAT...);
  - the boot ROM: the standard Ace ROM with two patches (the Jupiter Ace Archive's comparison,
    `docs/dt/bootrom-compare.png`): &002F-&0031 `22 18 3C` becomes `C3 15 F8` (a jump to the DOS's set-up at
    &F815), and &0096-&0097 `00 00` becomes `FD FF` (QUIT's link field pointing at DLOAD, so the dictionary search
    runs through the DOS's words first). The archive lists the patched ROM but offers no download, so the core
    should apply the two patches when the interface is fitted, not ask for another file;
  - the media: Simon Owen's `.dti` format (`deepthought/dti.txt`, "H2G2" header, a byte-level dump per track; the
    recording is FM-like with the bit values reversed, 4 us cells, MC6850 frames of 8 data bits, odd parity and a
    stop bit; each track a block of six &FF, &2A, the data and an 8-bit sum). The repository has no licence, so
    take only the facts of the format and write the reader from them; no code from `extract.py`.
  No `.dti` disk images are public, but XFORMAT makes a blank disk, so the interface can be tested end to end.
- No tape recording (`SAVE` to a blank tape): the deck's recording is not wired, as on the ZX81; the Ace's SAVE
  writes the same port, so it would only need `TapeDeck::record_level` calls in `out()`.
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
