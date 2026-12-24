<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Micronique Hector

## Status

The `hector` core emulates nine machines of the Interact / Victor / Micronique Hector line:
the Interact Family Computer, Hector 1, Hector 2HR, Victor, Hector 2HR+, Hector HRX with the
Disc II, Hector HRX with the mini Disc, Hector MX 40c and Hector MX 80c. Every model boots to
its menu in a test, the bitmap video (low and high resolution, the palette register and the
border) is checked, the keyboard types through the controller's buttons, real Interact/Hector 1
`.cin` tapes and a TOSEC Hector 2HR `.k7` load to their title screens, BASIC III `SAVE` records a
CSW tape that a fresh 2HR+ loads and `RUN`s to print 42, the TOSEC `[BIN]` files run from their
raw load address, the SN76477 and one-bit sounds play, and the Disc II and mini-disc controller
paths read and write blank formatted images, and BASIC III prints through the printer service.
Loader acceleration and CP/M / disk-BASIC booting remain open items (see below).

## The machines

| Model (`model`) | CPU and clock | Refresh | Memory and video at reset |
|---|---|---|---|
| `interact` (default maker's first) | Intel 8080, 2 MHz | 60 Hz | 2 KB ROM at 0000-3FFF (rest &FF), 0x4000-0x49FF video, RAM to FFFF, low resolution |
| `hector1` | Z80, 1.75 MHz | 60 Hz | 4 KB ROM, same video and RAM map |
| `hec2hr` | Z80, 5 MHz | 50 Hz | 4 KB ROM, 80 KB RAM (MAME's default), high-resolution video at C000, BR/HR switch |
| `victor` | Z80, 5 MHz | 50 Hz | 4 KB ROM, same as 2HR |
| `hec2hrp` (default) | Z80, 5 MHz | 50 Hz | 16 KB ROM with BASIC III, 80 KB RAM, high-resolution video at C000, BR/HR switch |
| `hec2hrx` | Z80, 5 MHz + Disc II Z80, 4 MHz | 50 Hz | 16 KB ROM, 80 KB RAM with banks, Disc II ROM (`d800k.bin`) |
| `hec2mdhrx` | Z80, 5 MHz | 50 Hz | `mdic1`+`mdicmb` ROM, 80 KB RAM, mini-disc page `mdic3`+`mdicmb` |
| `hec2mx40` | Z80, 5 MHz + Disc II Z80, 4 MHz | 50 Hz | three 16 KB ROM pages, 80 KB RAM, Disc II ROM |
| `hec2mx80` | Z80, 5 MHz + Disc II Z80, 4 MHz | 50 Hz | three 16 KB ROM pages, 80 KB RAM, Disc II ROM, 80-column monochrome video |

The Z80s run from a 140 MHz master tick unit (the least common multiple of 5, 4, 2 and 1.75
MHz): each T-state costs 28 (5 MHz), 35 (Disc II), 70 (8080) or 80 (1.75 MHz) ticks. The 50 Hz
keyboard/video interrupt is held until the Z80 acknowledges it; the 60 Hz models use the same
50 Hz interrupt timer. The Z80 clock switches between 5 MHz and 1.75 MHz on writes to 0x0804/0x0800
(MAME's `switch_bank_w`), and the frame length is accumulated exactly as a rational (50 Hz is
exactly 20 ms; 60 Hz alternates 2,333,333 and 2,333,334 master ticks over three frames).

## Hardware as emulated

### Memory and I/O

- **Interact / Hector 1**: 0000-3FFF ROM; 1000/1800 write the colour register; 2000-2003 and
  2800-2803 write the SN76477 AU lines and mixer; 3000 reads the cassette/joystick/paddle mux and
  writes the sound latch; 3800-3807 read the keyboard/joystick matrix (3807 also polls the fire
  buttons and paddle keys for their side effects); 4000-49FF is the shared low-resolution video
  RAM; 4A00-FFFF is RAM.
- **2HR, Victor, 2HR+**: the same map plus the 0x0800-0x0808 bank/clock latch (writes at offsets
  0, 4 and 8 select the VRAM/program bank on extended machines, the BR/HR flag and the CPU clock),
  and C000-FFFF reads/writes the 16 KB high-resolution video RAM.
- **HRX, HRX mini Disc, MX**: extended machines over 80 KB of RAM: 0000-3FFF is the ROM page
  selected by bank 2 (main ROM, page 1, page 2, or the mini-disc page); 4000-49FF is the
  low-resolution video RAM; 4A00-BFFF is RAM; C000-FFFF is bank 1 (program RAM at offset
  0x10000, or the 16 KB high-resolution video RAM). The MX pages switch by output ports 0x40,
  0x41 and 0x44 (0x42 on the 80c), and port 0x49 selects the 80c monochrome display on the 80c.
- **8255 PPI**: on the 2HR/Victor/2HR+ every I/O port is the PPI's four registers (A, B, C,
  command); HRX uses F0-FF, the MX F0-F3, the mini-disc F0-FF plus 04-07 (WD1793) and 08 (drive
  control). Port A/B/C carry the printer strobe and the Disc II's byte handshake (PC1/PC2 low move
  a byte, PC4/PC5 report a byte ready, PC7 is printer not-busy). The printer takes port A as PC0
  rises. BASIC III strobes it with the 8255's bit set/reset control words (port A, then PC0 set and
  cleared), which MAME stores as the mode word: MAME prints only when port A is written with PC0
  already high, so its LPRINT prints nothing. PC7 always reads ready, as in MAME, so LPRINT never
  waits when no printer is fitted.
- **Disc II** (HRX and MX): its own Z80 at 4 MHz with its ROM banked at 0000-3FFF (switched to
  RAM by any read/write of ports 00-0F), RAM at 4000-FFFF, the byte handshake at ports 30/40/50,
  the uPD765 status/data at 60/61 and the DMA data port at 70. An output to 50 controls the
  drive motors (bits 0-1), terminal count (bit 4) and the RNMI gate (bit 5); the uPD765 interrupt
  goes to the Disc II Z80's IRQ and its DRQ to NMI. The shared uPD765 gained its DMA mode for
  this board (see its README).
- **Mini Disc** (HRX mini Disc): output 08 selects the drive (bit 6, motor on), the side (bit 4)
  and the ROM page (bit 5: base ROM or mini-disc page), and 04-07 are the WD1793's four registers.

### Video

The active picture is MAME's bitmap layout: four 2-bit colour indices per byte, least significant
pair first. Low resolution is 32 bytes a line for 78 lines (visible 113 x 78, as MAME's
0..112/0..77); high resolution is 64 bytes a line for 228 lines (visible 244 x 228); the MX 80c
mode draws 8 monochrome pixels per byte in white or black (visible 487 x 228). The four colours
come from 0x1000 (colour 0 bits 0-2, colour 2 bits 3-5) and 0x1800 (colour 1 bits 0-2, colour 3
bits 3-5, colour 2 half-brightness bit 6). The 16-pen palette is MAME's: black, red, green,
yellow, blue, magenta, cyan and white at full brightness and the same eight at half brightness.
The picture sits in a 16-pixel black border (buffer 145x110 low resolution, 276x260 high
resolution, 519x260 for 80c); the view's virtual size is 4:3 (width x width*3/4).

### Sound

The **SN76477** is a new shared device (`src/devices/sound/sn76477`, ported from MAME). The Hector
programs its AU lines through 0x2000-2003 and 0x2800-2803 (bit 7 to AU0-7, bit 6 to AU8-15) and
its mixer bits through the low three bits of 0x3000; the resistor/capacitor table and pin mapping
are MAME's `init_sn76477`/`update_sound`. Its output, like the **one-bit sound** (bit 7 of the
0x1800 colour write, MAME's discrete node, low = on), goes through `StereoSynth` at 48 kHz from the
140 MHz master clock. 600 frames measure 576,000 stereo frames (12 s) at 50 Hz and 480,000
(10 s) at 60 Hz on the Interact.

### Keyboard, joysticks and paddles

The keyboard is the 8x8 active-low matrix of MAME's `hec2hrp.cpp` port map, read at 3800-3807.
The French machines use AZERTY legends; the Interact differs in the three punctuation keys
(KEY.1 bits 3, 4 and 6 have no shifted `@`, `&`, `#`). Controls are named by the key legends
("Key A", "Key 1", "Key Return", "Key Space", "Key *", "Key ?" ...). The on-screen keyboard
follows the real rows (number row, AZERTY row, QSDF row with Return, WXCV row with Shifts, and
Ctrl/Space), with shifted legends above in orange; wide keys (Space, Return, Tab, Backspace, Caps
Lock, Shift, Ctrl) are wide. The default PC bindings follow MAME's key codes (AZERTY positions:
"Key A" -> Q, "Key M" -> ; and so on). Joystick 0 (P1) and joystick 1 (P2) have four directions,
Fire and Pot + / Pot - (paddles), read through the 3807 side effects and the 3000/3008 mux as
MAME does; the paddle increments from 0x40 and clamps at 128.

### Cassette

The shared `hector_tape` format reads `.k7`/`.cin` (byte blocks: length byte, 0 meaning 256,
with a long leader, per-block sync tones and MAME's `0xFE` gap rule) and `.for` (822-byte blocks).
The tape deck plays pulse periods through a 3.5 MHz T-state clock scaled to the master clock;
WAV and CSW are read by the shared readers. The ROM's cassette I/O is MAME's: bit 6 of 0x1000
is the motor (play/stop), bit 7 the write bit (recording starts after six transitions with the
colour bits unchanged, as MAME), and 0x3000 returns the 15,625 Hz counter's low seven bits plus
the data-bit flag on rising edges. Recording writes a CSW through the MediaBay. Loading is
real-time (about 52 s for the 8 KB Interact Dogfight tape and 48 s for the 4 KB program in Cross
Bomber); loader acceleration is not implemented.

### Programs and disks

- **TOSEC `[BIN]` files**: identified as the raw program images of the matching `.k7` at load
  address 0x6000 (the `.k7`'s first block is `00 60 len_lo len_hi ff`: type, address high byte,
  length, checksum), with no tape framing. A "Program" media slot accepts `.bin` up to 24 KB,
  copies it to 0x6000, resets the CPU and starts it at 0x6000 (SP C000).
- **Disc II**: 5.25-inch drives, uPD765 on the Disc II Z80, raw images identified by size: 200K
  (40 x 1 x 10 x 512, sectors numbered from 0, `.he2`), 720K (80 x 2 x 9 x 512, `.he7`), 800K
  (80 x 2 x 10 x 512, `.he8`). Writing back emits the same raw geometry.
- **Mini Disc**: 3.5-inch drive, WD1793 clocked at 1 MHz, `.hmd` (70 x 2 x 9 x 512 from sector 1;
  an 80-track image is also accepted for convenience). Sector reads are paced at the disc's byte time.
- Both disk types expose `DriveActivity` ("5.25inch" / "3.5inch"), `DiskInfo` (sector layout)
  and write protection.

The models with the 8255 expose `emu::Printer` when the `printer` sync setting is on. `printed()`
holds the bytes strobed out in the last frame; the buffer is reserved and the output is not part
of the state.

## Controls

| Control | Action |
|---|---|
| `Key ...` | the matrix keys, named by their legends |
| `P1 Up/Down/Left/Right`, `P1 Fire`, `P1 Pot +`, `P1 Pot -` | joystick 1 and its paddle |
| `P2 ...` | joystick 2 and its paddle |
| `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape` | cassette transport |
| `Reset` | MAME's reset key: restarts the CPU, and on the machines with `m_is_hr` sets the HR flag, resets banks, the Disc II or the mini-disc |
| `Power` | full power-on: clears RAM, video RAM, colours, sound and peripherals |

Default bindings follow MAME's port map; the Interact's three punctuation keys have no shifted
legend. The on-screen keyboard shape is `hector`.

## Settings

The sync setting `model` (`interact`, `hector1`, `hec2hr`, `victor`, `hec2hrp` (default),
`hec2hrx`, `hec2mdhrx`, `hec2mx40`, `hec2mx80`) and the sync setting `printer` (default false)
are available. The printer setting applies to the models with an 8255 PPI:
`hec2hr`, `victor`, `hec2hrp`, `hec2hrx`, `hec2mdhrx`, `hec2mx40` and `hec2mx80`;
`interact` and `hector1` expose no printer service because they have no PPI. There are no cosmetic
settings. The launcher card is "Micronique Hector", maker "Micronique".

## Firmware

All files live in `tests/data/local/firmware/hector/` as `<MAME set>_<file>`; none is bundled.
Every SHA-1 below was computed with `sha1sum` and matches MAME's `ROM_START` blocks.

| File | Size | SHA-1 |
|---|---|---|
| `interact_interact.rom` | 2048 | `405806c97378abcf7c7b0d549430c78c7fc60ba2` |
| `hector1_hector1.rom` | 4096 | `1c106d6732bed743d8283d39e5b8248271f18c42` |
| `hec2hr_2hr.bin` | 4096 | `8c8b089166122eee565addaed10f84c5ce6d849b` |
| `victor_victor.rom` | 4096 | `d0f1bdcd39917fafc8859223ab38eee2a7dc85ff` |
| `hec2hrp_hector2hrp.rom` | 16384 | `71695941d689827356042ee52ffe55ce7e6b8ecd` |
| `hec2hrx_hector2hrx.rom` | 16384 | `744336b2acc76acd7c245b562bdc96dca155b066` |
| `hec2hrx_d800k.bin` | 4096 | `9782ee58f570042608d9d568b2c3fc4c6d87d8b9` |
| `hec2mdhrx_mdic1.bin` | 8192 | `e7bba14a72605238d2f8299da029b8320a563254` |
| `hec2mdhrx_mdic3.bin` | 8192 | `ddf441f40df014b237cdf17430d1989f3a452d04` |
| `hec2mdhrx_mdicmb.bin` | 8192 | `f2925b68002307562e2ea5e36b740e5458f0f0eb` |
| `hec2mx40_mx40c_page0.rom` | 16384 | `0c8c2e396ec8eb995d2b621abe06b6968ca5d0aa` |
| `hec2mx40_mx40c_page1.rom` | 16384 | `062aa6df0b554b85774d4b5edeea8496a4baca35` |
| `hec2mx40_mx40c_page2.rom` | 16384 | `66624ea040cb7ede4720ad2eca0738d0d3bad89a` |
| `hec2mx40_d800k.bin` | 4096 | `9782ee58f570042608d9d568b2c3fc4c6d87d8b9` |
| `hec2mx80_mx80c_page0.rom` | 16384 | `542391e482271be0997b069cf13c8b5dae28feec` |
| `hec2mx80_mx80c_page1.rom` | 16384 | `5de291bf3ae0320915133b99f1a088cb56c41658` |
| `hec2mx80_mx80c_page2.rom` | 16384 | `48307132e0f3fad0262859bb8142d108f694a436` |
| `hec2mx80_d800k.bin` | 4096 | `9782ee58f570042608d9d568b2c3fc4c6d87d8b9` |

## Media

- Slot `tape`: `.k7`, `.cin`, `.for`, `.wav`, `.csw`.
- Slots `drive_0` and `drive_1` on the Disc II models: `.he2`, `.he7`, `.he8`, `.img`.
- Slot `drive_0` on the HRX mini Disc: `.hmd`, `.img`.
- Slot `program` on every model: `.bin` (raw program at 0x6000).

Loading: on the Interact and the Hector 1 press L; the ROM starts the recorder itself. The shelf types the key and presses Play.

Starting machines: Interact "DEPRESS L TO LOAD TAPE" (L); Hector 1 "TAPEZ L:LECTURE K7
M:MONITEUR" (L to read a tape, M for the monitor); 2HR and 2HR+ menu (2 then 1 to choose the
Hector 1 cassette loader; 1 CASSETTE for a Hector 2 cassette; 3 BASIC III on the 2HR+); Victor
menu (R then L, as MAME's note); HRX / mini Disc / MX menu (5 then 1 to load a cassette, 4
DISQUETTE for a disk; the MX 40c adds ASSEMBLEX, BASIC 3X and MONITRIX, the MX 80c ASSEMBLEX Z80,
BASIC 3X and MONITRIX).

## Tests and results

Run `./scripts/build.ps1 -NoTest -Target vitrine_tests` and
`./build/win-msvc-debug/tests/vitrine_tests.exe "[hector]"`.

All 28 Interact tapes of MAME's software list were loaded by the shelf's own keys (2026-12-24) and reached their first question
or their game: the games, *Microsoft BASIC*, *EDU-BASIC*, *Music Maestro* and the diagnostic tape among them.

The suite (`src/cores/hector/tests/hector_tests.cpp`) covers: every model booting to its menu
with the ROM-font OCR and the border; the keyboard through the controller on every model
including BASIC III `PRINT 6*7` -> 42; both resolutions, the palette register and the BR switch;
the MX 80c's 80-column picture (487 x 228 in a 519 x 260 frame, a patterned screen's pixels and pinned
hash, a 45-character line not wrapping at 40) and the MX 40c's 40 columns (the same line wrapping);
Interact and Hector 1 loading the real Interact Dogfight `.cin` to its title; the 2HR+ loading
the TOSEC Cross Bomber `.k7` to its title and its `.bin` from 0x6000; the 2HR+ loading the
Interact tape with 2 then 1; BASIC III `10 PRINT 6*7`, `SAVE "TEST"`, Stop Tape, the exported CSW
loaded on a fresh 2HR+ and `RUN` printing 42; the one-bit and SN76477 sounds and the exact 600
frame audio lengths; the on-screen keyboard rows, legends, joystick/paddle inputs and bindings;
the Disc II with a blank formatted 200K image (the Disc II ROM reports "DISQUETTE ... MAUVAISE",
drive A spins and the DiskInfo report shows ten 512-byte sectors); the mini-disc menu, WD1793
Read Address (C=0 H=0 R=1 N=2) and Write Sector with `.hmd` write-back; and savestate replay on
all nine models. BASIC III `LPRINT "hello"` on the 2HR+ prints `hello` and a carriage return
through `emu::Printer`; with the printer off there is no service, and the Interact has none.
Shared device tests: `src/devices/sound/sn76477/tests` and
`src/devices/storage/tape/formats/hector_tape/tests` (tag `[hector]`).

Verified so far: `[hector]` passed 2110 assertions in 15 cases (see the progress log for the
commands and timings); boot screens were dumped for all nine models and viewed, the sound lengths
checked with `vitrine-cli` (576,000 stereo frames = 12.0 s at 50 Hz, 480,000 = 10.0 s at 60 Hz),
and the shared `[floppy]`, `[upd765]`, `[wd1793]`, `[osk]` and `[allcores]` tags passed.

Our own test ROM, `tests/roms/hector/`, runs without anyone's firmware (`[testrom]`): the RAM and its banks, each picture
mode, the sound, the interrupt loops, the keyboard and controllers, on the Interact and each Hector.

## Open items

- **Loader acceleration** is not implemented: cassette loads run in real time (about 50 s per game).
  Tried 2026-12-19 (branch `cp/hector-accel`, not merged): the byte reader's edge wait is
  `LD A,(&3000); XOR L; JP P,self` (27 T-states, 3 opcode fetches) at &03D4 in the 2HR, 2HR+ and
  Victor ROMs and &02B8 in the HRX's; skipping its passes up to the next tape edge, with the
  counter's offset moved by the same time, made the loads differ from real time from &6000 up
  (with a margin of 2 passes or 20). The delay loops at &0407 (2HR+) and &03BE (HRX) are the
  save routine's, not the loader's. Why the skip corrupts the load is not yet known.
- **CP/M and disk BASIC boot** are untested: there are no disk images in the local media. The
  Disc II controller path is tested only as far as the ROM's disk-boot attempt on a blank
  formatted image and the uPD765's own shared tests; no CP/M or Hector disk was booted.
- **The Hector 1 runs at 5 MHz**, not the 1.75 MHz said above: only the clock switch, which it hasn't, slows the Z80. Our test
  ROM counts 0BD0h loops between two interrupts where 0420h are due (found 2026-12-24, not changed).
- **The Disc II's RAM is the Hector's**: both processors write the same 64K array, though the box has RAM of its own. Our test
  ROM uses none there (found 2026-12-24, not changed).
- **Timing accuracy**: the Interact's 8080 is stepped an instruction at a time (the 8080 core
  has no per-T-state bus callbacks); cassette reads are quantised to instruction boundaries there
  (the `.cin` loads still succeed). The Interact's 50 Hz interrupt period and the MAME VBlank
  timing are approximate; MAME itself marks the sound timing imperfect.
- **Sound volume and mix** are the devices' own scales, not measured against a real Hector.
- **The Interact's host keys** follow the French layout, though the machine is QWERTY: a core has one set of default
  bindings for all its models. Its on-screen keyboard has its own rows, from a photograph.
- The other models' on-screen rows and wide keys are reconstructed from MAME's key codes
  and legends; no manual photograph was available to check the keycap shapes and case colour.

## Decisions

- **CPU of the Hector 1**: MAME configures the Hector 1 with a Z80 at 1.75 MHz (the Interact is
  the 8080 at 2 MHz), so the core follows MAME.
- **Master clock**: 140 MHz gives whole ticks for every CPU clock used (5, 4, 2 and 1.75 MHz) and
  makes the 60 Hz frame a rational accumulated exactly; `StereoSynth` is clocked from it.
- **Active picture and border**: MAME's visible rectangles (113x78 low, 244x228 high, 487x228
  80c) are drawn inside a 16-pixel black border; the view is 4:3.
- **Recording**: the MAME write-bit threshold (six transitions) starts recording; `Record Tape`
  calls the deck's `record()`, and Stop Tape/engine stop commits the block; `written()` emits CSW.
- **Program images**: TOSEC `[BIN]` is the K7 program payload; the core adds a Program slot that
  loads it at 0x6000 and starts it there.
- **Disc II DMA**: the shared uPD765 gained DMA mode (`dma_read`/`dma_write`, DRQ callback,
  state version 4) because the Disc II ROM uses DRQ/NMI and port 70; non-DMA users are unchanged.
- **Mini-disc geometry**: 70 tracks, 2 sides, 9 sectors of 512 bytes from sector 1 (MAME's
  `hector_minidisc.cpp` format line); an 80-track image is accepted too.
