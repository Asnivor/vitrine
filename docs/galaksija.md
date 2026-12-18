# Galaksija and Galaksija Plus

The `galaksija` core runs the **Galaksija** (1983, Voja Antonić, sold by Elektronika inženjering)
and the **Galaksija Plus** (1985, Nenad Dunjić). Both models boot their own BASIC ROM to the
`READY` prompt, answer `PRINT 6*7` with `42`, load TOSEC cassettes through the ROM's `OLD` command,
and run software from `.gtp`, WAV, CSW and `.gal` media. The Plus has ROM C, its high-resolution
graphics mode and the AY-3-8910 sound chip.

## Status

Built (2026-12-14):
- **Models.** `Galaksija` (default) and `Galaksija Plus` as the `model` sync setting. The original
  uses ROM A v29 with ROM B by default, the v28/v28p ROM A alternatives, Mipro or Eling character
  ROMs, and 2K, 6K (default), 22K, 38K or 54K RAM. The Plus uses ROM A v29c (booting ROM C at
  &E000), ROM B, ROM C, its 46K RAM at &2800–&DFFF and the AY.
- **CPU.** The shared T-state Z80 at 3.072 MHz (6.144 MHz / 2), interrupt mode 1 for text and the
  Plus's ROM C (and IM 2 for the Plus graphics ISR), 61,440 T-states per 50 Hz frame.
- **Video.** No video chip: the CPU's refresh register (I:R) and the output latch make the picture.
  The full 384 x 208 PAL field is drawn with borders (48 character cells x 208 scanlines). Text mode
  (32 x 16 characters from the 2K character ROM, 12 scanlines a row) and the Plus's bitmap mode
  (32 bytes = 256 pixels a scanline, 208 lines) are both modelled from the refresh stream and the
  latch. The MAME `m_start_addr` hack is not used: the Plus's ISR sets I/R and the latch for each
  32-byte line and the normal refresh-based display shows the bitmap.
- **Sound.** The Plus's AY-3-8910 at 1.536 MHz through `StereoSynth`; the cassette output bit on
  both models through the same synth at low level. 600 frames produce exactly 12.0 seconds of
  48 kHz stereo audio.
- **Keyboard.** The 56-contact scanner at &2000–&2037 (mirrored through &27FF), named for the key
  legends, with an on-screen keyboard in the machine's rows (`.osk.galaksija`), a default PC
  binding, and `Reset` and `Power` controls.
- **Tape.** `.gtp` (MAME's `gtp_cas.cpp` waveform) plus WAV and CSW on the shared `TapeDeck`, with
  Play/Stop/Rewind/Next/Previous/Record buttons. `OLD` loads TOSEC programs and `SAVE` writes to a
  blank CSW recording. Loader acceleration is a sync
  setting on by default: the ROM's byte reader at &0EDD takes the GTP payload bytes (the 100-byte
  zero sync and the payload including its header and checksum) directly and reproduces the reader's
  register and flag side effects, so the ROM's own loader still parses the header and checks the
  result; a test compares its memory with a real-time load byte for byte.
- **Snapshots.** `.gal` files (MAME's 8268-byte V1 and 8244-byte V2 formats) load as the `snapshot`
  media slot, restoring the Z80 registers and the 6K RAM image.
- **Services.** Memory domains (RAM, System Bus, ROM A/B/C, Character ROM), Debuggable,
  Disassembler, Tracer, ExecHooks (exec, step, port-write, RAM access), MediaBay, TapeDeck,
  DriveLight, OnScreenKeyboard, SoundChipLog (the Plus's AY).
- **Tests.** The `[galaksija]` tests cover both models' boot, typing `PRINT 6*7`, the ROM A/RAM/chargen
  variants, determinism and state round-trip, accelerated vs real-time tape load, `.gtp`/WAV/CSW and
  `.gal` media, tape SAVE recording and reload via `OLD`, halfway-save state replay, the Plus's GRAPH/PLOT bitmap and AY sound, the Plus hi-res game, the on-screen
  keyboard and the firmware declarations. `[allcores]` and `[osk]` pass.

## The machines

- **Galaksija (1983).** Z80A at 3.072 MHz, 4K ROM A (BASIC), 4K ROM B, 2K character generator, 2K
  RAM on the basic kit (MAME's model ships 6K by default and offers 2K, 22K, 38K and 54K), 32 x 16
  text display with block graphics in the character ROM, cassette interface, no sound chip.
- **Galaksija Plus (1985).** The same CPU and ROM A/B, plus ROM C (4K at &E000) with its BASIC
  commands (`GRAPH`, `ETEXT`, `PLOT`, `DRAW`, `LINE`, `SOUND`, ...), 46K RAM at &2800–&DFFF, an
  AY-3-8910, and a 256 x 208 bitmap mode. The Plus's ROM C print hook renders characters into the
  bitmap in graphics mode; `GRAPH` switches the display to it and `ETEXT` returns to text.

## The hardware, as emulated

### Clocks and the frame

The crystal is 6.144 MHz: the Z80 runs at half (3.072 MHz) and the pixel clock is 6.144 MHz (two
pixels per CPU T-state). A character cell is 8 pixels = 4 T-states, a 48-cell scanline is 192
T-states, and a 50 Hz frame is 320 scanlines = 61,440 T-states. Each frame asserts the Z80 /INT at
frame start; the interrupt acknowledge starts the video cell counter.

### Memory map

| Address | Galaksija | Galaksija Plus |
|---|---|---|
| 0000–0FFF | ROM A (4K) | ROM A (v29c normally) |
| 1000–1FFF | ROM B (v28 without ROM B: &FF) | ROM B |
| 2000–27FF | keyboard reads (&2000–&2037, mirrored) and latch writes (&2038–&203F, mirrored) | same |
| 2800–3FFF | RAM (the configured size; 6K default) | RAM (46K through DFFF) |
| 4000–DFFF | RAM if fitted, else reads &FF | RAM |
| E000–EFFF | unmapped (&FF) | ROM C |
| F000–FFFF | unmapped (&FF) | ROM D (erased, &FF) |

The keyboard read returns &FE when the addressed contact is down and &FF when it is up; contact 0 is
the cassette input. The latch write drives the video row/mode/address bits and the cassette output.
RAM powers on cleared (deterministic); a reset leaves RAM alone.

### Video

The video circuit reads the byte at refresh address `(I << 8) | R | (~latch & 0x80)`:

- **Text mode** (latch bit 1 clear): the byte's low six bits (with bit 7 as bit 6, bit 6 cleared)
  index a 7-bit character in the character ROM; the latch's bits 2–5 select the row (rows 1–12 are
  displayed; row 0 is the blank border). The ROM's interrupt routine runs 16 rows of 12 scanlines.
- **Bitmap mode** (latch bit 1 set): the byte is eight pixels (`^ 0xFF`: a zero bit is white). The
  Plus's IM 2 interrupt routine at ROM C `E3FB` sets I, R and the latch for each 32-byte line,
  decomposing the linear framebuffer address `(top-0x1A00)+0x20 + y*32 + x/8` into the Z80's R
  low 7 bits, the latch's bit 7 (address bit 7) and I (the page, carrying when the row crosses 256).

A cell counter samples the counters and latch every 4 T-states (with the byte read from the
video RAM), places the 48 cells of a line across the 384 pixels and the 208 visible lines, with the
32-character field centred (8-cell borders left and right) and the 192 text lines from the top
(16 blank lines at the bottom; the Plus bitmap uses all 208 lines). The first duplicate cell at a
text row's start is suppressed, as MAME's `gal_video` does.

The MAME driver's TODO questions its graphics hack (`m_start_addr` and a linear read of the bitmap
without using I/R). It is not needed and is not used: modelling the refresh address and latch
faithfully shows the Plus's bitmap from its ISR (verified with `GRAPH`/`PLOT` and a TOSEC Plus
game).

### Sound

The Plus's AY-3-8910 (ports 0/1, decoded on A0 only, as MAME maps it) is clocked at 1.536 MHz and
summed into `StereoSynth` with the rest of the machine at 48 kHz. The cassette output from latch
bits 6 and 2 is a low-level square wave into the same synth on both models.

### Tape and loader acceleration

`.gtp` blocks are converted to pulse blocks exactly as MAME's `gtp_cas.cpp` synthesises them: an
interblock pause, 100 zero sync bytes, then each payload byte with 150-sample bit cells (75 samples
for a one's two cycles) at 44.1 kHz, converted to the shared deck's 3.5 MHz T-state periods. WAV
and CSW go through the shared readers. The ROM's `OLD` command reads bytes through its timing
routine at &0EDD. With `accelerate` on (default), the GTP block's 100 zero sync bytes and payload
are returned from that routine directly (the caller's CALL is popped and the routine's tail at
&0E93 — `ADD A,B; LD B,A; RST 10` — is emulated, including the A/B and compare flags the loader's
loop uses); the ROM loader still parses the header and verifies the loaded data. WAV and CSW use
the real timing. The deck is moved to the end of the block when the stream is consumed.

### Snapshots

`.gal` snapshots (MAME's 8268-byte V1 and 8244-byte V2 images) restore the Z80 registers, IFF, IM,
I/R and the 6K RAM image at &2800. They are inserted in the `snapshot` media slot (non-queuing).

## References and licences

- MAME's Galaksija driver (`galaxy.cpp`, BSD-3-Clause, copyright-holders Krzysztof Strzecha and
  Miodrag Milanovic) and its GTP cassette format (`src/lib/formats/gtp_cas.cpp`, BSD-3-Clause,
  copyright-holder Miodrag Milanovic) were the reference for the memory map, keyboard matrix,
  latch, video timing, .gal snapshot layout and GTP waveform. The required notice for
  `src/cores/galaksija/*` is in `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-galaksija-BSD-3-Clause.txt`.
- The Galaksija and Galaksija Plus ROMs and TOSEC media are local reference data, never committed.
- Shared devices reused: the T-state Z80 (`devices/cpu/z80`), AY-3-8910 (`devices/sound/ay3891x`),
  `StereoSynth`, the tape deck and WAV/CSW readers (`devices/storage/tape`).

## Firmware

The local test set is `tests/data/local/firmware/galaksija/` (MAME's set names); the firmware
manager resolves each declared id by SHA-1. Every file below is declared by the core (required
false: a model needs the ones it selects; a missing one raises a clear error or a SKIP in tests).

| Id | File in the local set | Description | SHA-1 | Size |
|---|---|---|---|---|
| galaksija.rom_a_v29 | galaxy_rom_a_v29.dd8 | Galaksija ROM A v29 | `aea7a4c0c7ffe1f212f7b9faecfd728862ac6904` | 4096 |
| galaksija.rom_a_v29c | galaxy_galaxyp_rom_a_v29c.dd8 | Galaksija Plus ROM A v29c (boots ROM C) | `fdddae2b08d0dc81eb6191a92e60ac411d8150e9` | 4096 |
| galaksija.rom_a_v28 | galaxy_rom_a_v28.dd8 | Galaksija ROM A v28 | `ffc6bf2ec09eabdad76604a63f5dd697c30c4358` | 4096 |
| galaksija.rom_a_v28p | galaxy_rom_a_v28p.dd8 | Galaksija ROM A v28 patched to boot ROM B | `dfc92163654a756b70f5a446daf49d7534f4c739` | 4096 |
| galaksija.rom_b | galaxy_rom_b_v5.dd9 | Galaksija ROM B v5 | `5d5ab4313a2d0effe7572bb129193b64cab002c1` | 4096 |
| galaksija.rom_c | galaxy_galaxyp_rom_c.bin | Galaksija Plus ROM C | `b507b9026844eeb757547679907394aa42055eee` | 4096 |
| galaksija.chr_mipro | galaxy_chr_mipro.dd3 | Mipro character ROM (logo) | `cc73b0386b84383b4841e58a1c328cb67b0121d8` | 2048 |
| galaksija.chr_eling | galaxy_chr_eling.dd3 | Eling character ROM (logo) | `19429a61dc5e55ddec3242a8f695e06dd7961f88` | 2048 |

SHA-1s were computed with `sha1sum` and match MAME's `ROM_START (galaxy)` and `ROM_START (galaxyp)`.

## Controls

- **Keyboard controls:** `Key A`…`Key Z`, `Key 0`…`Key 9`, `Key ;`, `Key :`, `Key ,`, `Key =`,
  `Key .`, `Key /`, `Key Up`, `Key Down`, `Key Left`, `Key Right`, `Key Space`, `Key Enter`,
  `Key Break`, `Key Repeat`, `Key Delete`, `Key List`, `Key Shift` — named for the legends on the
  machine's key caps. `*` is Shift + `Key :`; the controller exposes the keys, not characters.
- **On-screen keyboard:** `.osk.galaksija` in the real rows: the number row; QWERTYUIOP;
  ASDFGHJKL and `;` `:`; SHIFT ZXCVBNM `,` `=` `.` `/`; LIST, a wide SPACE, DELETE, REPEAT, BREAK,
  ENTER and the four arrows. Special keys use the modifier colour and SPACE/ENTER/SHIFT are wide.
- **Tape:** `Play Tape`, `Stop Tape`, `Rewind Tape`, `Next Tape Block`, `Prev Tape Block`.
- **Power:** `Reset` and `Power`.
- **Default PC bindings:** Return is Enter, Space is Space, Left/Right Shift are Shift, Backspace
  and Delete are Delete, Tab is List, Pause is Break, Insert is Repeat, the arrow keys are the
  arrows, and the punctuation keys map to the nearest PC key (apostrophe is `:`/`*`, semicolon is
  `;`/`+`, comma/equals/period/slash are themselves). Use Shift with `Key :` for `PRINT 6*7`.

## Settings

Sync settings (the model keeps its own values of `rom_a`, `rom_b`, `ram` and `chargen`):

| Key | Default | Values | Meaning |
|---|---|---|---|
| model | Galaksija | Galaksija, Galaksija Plus | The machine. |
| rom_a | v29 (Plus: v29c) | v29, v28p, v28, v29c | The 4K ROM A at &0000. v29c is the Plus's boot-ROM-C image. |
| rom_b | true | true, false | ROM B at &1000; off gives a v28 ROM A machine without it. Plus requires it. |
| chargen | Mipro | Mipro, Eling | The 2K character generator (glyphs differ at the logo characters 0 and 0x27). |
| ram | 6 | 2, 6, 22, 38, 54 | Galaksija RAM in K; the Plus has 46K at &2800–&DFFF. |
| accelerate | true | true, false | Take GTP payloads directly from the ROM's byte reader; off is real-time. |

There are no cosmetic settings.

## Media

| Slot | Extensions | What |
|---|---|---|
| tape | gtp, wav, csw | Cassette images on the shared tape deck. |
| snapshot | gal | MAME .gal snapshot (V1 8268 bytes, V2 8244 bytes), applied at once. |

The tape plays only when `Play Tape` is pressed (`Stop Tape`, `Rewind Tape`, block skip too); the
Galaksija has no computer-controlled cassette motor. Queueing, savestate identity and position are
the shared `MediaQueue` and `TapeDeck` ones.

## Tests and results

`vitrine_tests.exe "[galaksija]"`: 12 test cases, 855 assertions, all passing (the test file is
`src/cores/galaksija/tests/galaksija_tests.cpp`). The tests that need local files skip with
"(local)" when they are absent. `[allcores]` and `[osk]` pass.

Checked by hand with `vitrine-cli run --dump` and the GUI capture:
- 600 frames of both models gave 12.00 s of 48 kHz stereo audio (576,000 frames).
- PNGs were inspected: the Galaksija and Plus boot to the logo/`READY` prompt in the centred text
  field with 64 px left/right and 16 px bottom border; the Mipro logo glyph appears; the Tetris
  TOSEC `.gtp` title screen renders its chain-link border and block graphics; the original
  Highres demo renders its curved image; the Plus GRAPH/PLOT bitmap and the Svetleci Bicikli Plus
  title prompt render in the hi-res mode; a loaded Tetris `.gal` shows its BASIC listing.

## Open items

- **Keyboard physical row order.** The matrix is MAME's (the wiring and key contacts are exact);
  the on-screen keyboard's assignment of the special keys (LIST, DELETE, REPEAT, BREAK, ENTER and
  the arrows) to the bottom row is a reconstruction, since no photograph of the real case is local.
- **Pac Man Plus (Plus TOSEC)** loads and shows its `SCORE`/`LIVES` line, but its playfield was not
  seen (its runtime may use a display path not yet understood, or be waiting on input). Other Plus
  software (`Svetleci Bicikli Plus`) runs in hi-res.
- **Tetris Plus (Plus TOSEC)** has a nonstandard first 16-byte block (`type 0` payload containing a
  name) and a `type 1` data block; the GTP reader treats both data types as standard waveforms, but
  its malformed first block would need a specific workaround.
- Tape recording (`Record Tape`) writes CSW and reloads the recorded BASIC program with `OLD`.
  Loader acceleration covers GTP blocks only; WAV/CSW play real time.
- The .gal snapshot loader does not restore the CPU's HALT flag or the latch/video state (MAME's
  snapshot format does not carry them either); after loading, the screen refreshes from the next
  interrupt.
- The 12 vs 13 glyph rows question: the ROM displays row bits 1..12 (12 scanlines a text row); the
  character ROM's row 13 is not scanned, as in MAME.

## Decisions

- **Models** are the two MAME machines, `Galaksija` and `Galaksija Plus`; ROM A/B/chargen/RAM are
  sync settings with per-model defaults (Plus: ROM A v29c, ROM B on, RAM 46K fixed).
- **Video** follows MAME's refresh/latch model but keeps the Plus ISR's real I/R/latch sequence
  instead of MAME's graphical hack; the 48-cell line is aligned so the 32-character field is
  centred (8-cell borders), and the visible height is MAME's 208 lines.
- **Loader acceleration** is done at the ROM's byte reader (&0EDD), preserving its register/flag
  tail, rather than a RAM-patching shortcut, so the ROM's header parsing and checksum remain in
  the loop.
- **Snapshot slot** applies a .gal image immediately on insertion (like the CPC's SNA slot), since
  the format is a complete machine state rather than a program to run.
- **Osk style** is `galaksija`, with a light case, dark grey keys and the shifted symbol above the
  legend; the bezel choice is the period black-and-white TV (`bwtv`).
