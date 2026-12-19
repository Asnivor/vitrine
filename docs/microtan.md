<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tangerine Microtan 65

## Status

The `microtan` core runs the **Microtan 65** and the **Micron**. Both reach TANBUG's prompt.
With the TANEX board fitted, Microsoft BASIC starts (typed `BAS` on the Microtan 65; the
Micron's TANBUG V1 has no `BAS` command, so its XBUG monitor's `GE2ED` enters BASIC's cold start)
and `PRINT 6*7` prints `42`, typed through the controller's buttons. The 32 x 16 character display
and its chunky graphics appear in the 256 x 256 active area inside the 384 x 312 black border.
MAME's `.m65` snapshots and TOSEC `[M65]` snapshots load to their title screens (Astro Fighter,
Moon Cresta, Space Invasion); TOSEC `[HEX]` programs load and run (Breakout reaches its version
prompt). Cassettes load WAV recordings through the TANEX VIA 0 interface (`pgmdemo.wav` loads
PGMDEM.B in BASIC), BASIC `SAVE`/`LOAD` round-trips a program recorded to CSW, and loader
acceleration gives the same memory as a real-time load. Sound is the 1-bit latch at &BC04 and the
cassette monitor, plus the optional Bulldog board's two AY-3-8910s.

## Machines

| Model setting | Board | Notes |
|---|---|---|
| `mt65` (default) | Microtan 65 motherboard | TANEX, TANRAM and Bulldog sound board slots fitted (each selectable) |
| `micron` | Micron mini-motherboard | MT65 CPU card and TANEX only; no TANRAM or sound-board slots; TANBUG V1 from the two nibble ROMs |

The **Microtan 65** is a 6502 at 750 kHz (6 MHz / 8), 512 bytes of system RAM at &0000, 512 bytes
of video RAM at &0200, TANBUG at &F800, the keyboard/keypad and delayed-NMI latch at &BFF0-&BFF3,
and 50.08 Hz video (384 x 312 at 6 MHz). The **TANEX** board adds 7K of RAM at &0400-&1FFF, two
6522 VIAs (&BFC0, &BFE0), a 6551 ACIA (&BFD0), the cassette interface on VIA 0, and Microsoft
BASIC, the Toolkit and XBUG at &C000-&F7FF. The **TANRAM** board adds 39K at &2000-&BBFF
(32K dynamic and 7K static). The **Bulldog** sound board has two AY-3-8910s at &BC00-&BC03.
The IC at &BC04 is a 1-bit sound latch (MAME's Space Invasion sound byte).

## Hardware as emulated

* **CPU and frame**: the shared cycle-stepped NMOS 6502 (`devices/cpu/m6502`), one CPU cycle =
  eight 6 MHz video clocks. The frame is exactly 312 lines x 48 CPU cycles = 14,976 CPU cycles,
  so `refresh_rate()` is 6,000,000 / 119,808 = 50.0801 Hz. The 256 x 256 visible character area
  is centred in the 384 x 312 buffer (64-pixel side borders, 28-line top and bottom borders) in
  black; the foreground is white, green or amber from the cosmetic `phosphor` setting.
* **Video RAM and chunky graphics**: writes to &0200-&03FF latch the chunky-graphics flag into a
  per-cell shadow buffer, as MAME's `videoram_w` does. Reading &BFF0 turns the flag on; writing
  &BFF3 turns it off. A normal cell draws the 8 x 16 glyph from `charset.rom` (the 2K ROM's 128
  characters repeated for the upper half, so character code bit 7 is ignored); a chunky cell
  draws the code's eight bits as a 2 x 4 grid of 4 x 4 blocks (low bits top row, bit 0 left).
* **BFFx latch**: reading &BFF3 returns the keyboard value with the interrupt flag in bit 7;
  writing &BFF0 clears the keyboard interrupt; writing &BFF1 requests the delayed NMI eight CPU
  cycles later (TANBUG's single step); writing &BFF2 sets the MT006 column and strobe; the latch
  aliases every four bytes through &BFF0-&BFFF.
* **Memory map**: system RAM &0000-&01FF, video RAM &0200-&03FF, TANEX RAM &0400-&1FFF (when
  fitted), TANRAM &2000-&BBFF (when fitted and the bus block register selects page 0), I/O
  &BC00-&BFFF, TANEX ROM &C000-&F7FF, TANBUG &F800-&FFFF. A write to &FFFF sets the Microtan
  bus's block register (read block = bits 4-6, write block = bits 0-2, page 0 = TANRAM).
* **TANEX**: the two 6522 VIAs run at the CPU clock (each CPU cycle is one phi2 half-pair in the
  shared `Via6522`); VIA 0 port A is the active-low joystick (bits 2-3 fire, 4 left, 5 up,
  6 right, 7 down); VIA 0 PB7 is the cassette write signal (through T1's PB7 output in XBUG's
  tape routines or the port bit); CB2 is the cassette read signal, sampled each CPU cycle from
  the tape deck; VIA 0 and VIA 1 IRQs are ORed with the keyboard IRQ. The 6551 ACIA is the
  shared register-only `Mos6551` (no serial device is modelled). The software reset values of
  both VIAs are applied at reset.
* **Cassette**: a `TapeDeck` at 750 kHz / 3.5 MHz; WAV and CSW images are read through the shared
  tape formats. BASIC's `SAVE` (XBUG's tape routines) writes VIA 0 PB7 pulses; `SAVE`/`LOAD`
  record and play at the chosen FAST? speed. Recording captures PB7 changes into a deck block and
  `MediaBay::written()` exports it as CSW. The cassette signal (EAR while playing, PB7 while
  recording) and the &BC04 1-bit latch are mixed through `OneBitBeeper`s into `StereoSynth`; the
  two AY-3-8910s run at 750 kHz and mix mono at the setting's volume.
* **Keyboard**: MT009 ASCII keyboard (default): the MAME MT009 scan at 45 Hz (9 input rows of 8
  keys, modifiers Shift, Control and Caps Lock/ALFA LOCK), a 7-bit latched ASCII code and a
  strobe interrupt; ALFA LOCK starts latched on, as MAME's MT009 has it. MT006 hex keypad
  (option): four column lines written to &BFF2, a 5-bit row read at &BFF3, strobe on bit 4. TANBUG
  detects the keypad at reset through the strobe bit; with the TANEX ACIA fitted TANBUG V2.3
  clears its keypad flag (so the keypad is usable on a bare machine and by software reading
  &BFF2/&BFF3 directly).
* **Snapshots and programs**: the 8263-byte DMP `.m65` format (8K RAM, 64 bytes of chunky bits,
  7 CPU registers) and the variable-size M65 snapshot format of MAME's `microtan_m.cpp`; `.hex`
  quickloads parse Intel HEX or the Zillion text format (go address from the first `G<hex>` line,
  data blocks between `{ }`, stopping at labels/mnemonics). A snapshot or program applies at
  insertion, zeroing the lower 8K RAM for a `.hex` as MAME's quickload does, and starts the CPU at
  the snapshot/`G` address.

## References and licences

* MAME `src/mame/tangerine/microtan.cpp`, `microtan.h`, `microtan_m.cpp`, `microtan_v.cpp`
  (GPL-2.0-or-later, copyright-holders Juergen Buchmueller and Nigel Barnes): memory map, video
  RAM and chunky graphics, BFFx latch, snapshot and `.hex` loaders. Ported under GPL-3.0-or-later;
  the full licence text is the repository's `LICENSE`, see also
  `licenses/MAME-microtan-GPL-2.0-or-later.txt`.
* MAME `src/mame/tangerine/bus/tanbus/` (`tanbus`, `tanex`, `tanram`, `bullsnd`) and
  `keyboard/` (`keyboard`, `mt006`, `mt009`), (BSD-3-Clause, copyright-holder Nigel Barnes):
  the bus, boards, keyboard interface, MT009 key table/scan and MT006 keypad. See
  `licenses/MAME-microtan-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`.
* The 6502, 6522, 6551, AY-3-891x, one-bit beeper, band-limited synth, tape deck/formats and CRT
  pieces are Vitrine's existing shared devices (see their README files).

## Firmware

All are local-only, declared by SHA-1 in `src/cores/microtan/firmware.cpp`; the host's firmware
manager resolves them from `tests/data/local/firmware/microtan/`.

| Requirement id | File(s) | Size | SHA-1 | Required |
|---|---|---|---|---|
| `microtan.tanbug23` | `mt65_tanbug23.k3` | 2048 | `de277e942eefa11a9a6defe3d7d03071d5100b68` | yes |
| `microtan.tanbug23p.f800` | `mt65_tanbug_2.rom` | 1024 | `c8fb3d33ce2beaf624dc75ec57d34c216b086274` | no |
| `microtan.tanbug23p.fc00` | `mt65_tanbug.rom` | 1024 | `c7fe4c174523aaaab30be7a8c9baf2bc08b33968` | no |
| `microtan.tanbug31` | `mt65_tanbug31.k3` | 2048 | `55fe645363cd5f2015a537be6f7a00de33d1bea5` | no |
| `microtan.tanbug3b` | `mt65_tanbug3b.k3` | 2048 | `b37cddf97b6324ab0647479b5b013a9b3d47ddda` | no |
| `microtan.tugbug11` | `mt65_tugbug11.k3` | 2048 | `9e56fbd6c07b1dc5c10e7b574a5ea26405781a3d` | no |
| `microtan.micron.tanbug1.g2` | `micron_tanbug1.g2` | 1024 | `c1a020d86830ee475ee75c847e98f7a02d467659` | no |
| `microtan.micron.tanbug1.h2` | `micron_tanbug1.h2` | 1024 | `49784749599255458ba5513d8c2fc58c4df39515` | no |
| `microtan.charset` | `mt65_charset.rom`, `spinveti_charset.rom` | 2048 | `a3a2f74149107f8b8f35b15069c71f3aa843d12f` | yes |
| `microtan.mt009.rom` | `microtan_kbd_mt009_ascii_v1.bin` | 2048 | `89dcc0712745ed9ba876a78eefd55e9a54fc4fad` | no |
| `microtan.tanex.basl` | `tanbus_tanex_basl.j2` | 4096 | `15a98941a672ff16242cc73f1dcf1d81fccd8910` | yes |
| `microtan.tanex.basm` | `tanbus_tanex_basm.h2` | 4096 | `c6fea4d65b7c52f43aa1589cace9467349a0f290` | yes |
| `microtan.tanex.bash` | `tanbus_tanex_bash.d3` | 2048 | `7e1bca84bab79d94a4ab8554d23e2bc28ccd0384` | yes |
| `microtan.tanex.toolkit` | `tanbus_tanex_toolkit.e2` | 2048 | `f41895df4a733dddfaf1c89ecff5040addcab804` | yes |
| `microtan.tanex.xbug` | `tanbus_tanex_xbug.g2` | 2048 | `9f2626e09e7604ae6e8aa55c4f3a8ace3667348b` | yes |
| `microtan.tanex.fforth.j2` | `tanbus_tanex_fforth.j2` | 4096 | `3201c90d8183e49b8ca683dcc383278b31683297` | no |
| `microtan.tanex.fforth.h2` | `tanbus_tanex_fforth.h2` | 4096 | `b82900f40de52beb5a4ea12abb8eaaf55665cf01` | no |
| `microtan.tanex.assem12` | `tanbus_tanex_assem12.j2` | 4096 | `8832964eb647b5bf3fe954e52218ed27cf885667` | no |
| `microtan.tanex.hrgtkt` | `tanbus_tanex_hrgtkt.e2` | 2048 | `544c2a3d58f07dfaa90f022f059129d6b8b659d6` | no |
| `microtan.tanex.vdutkt` | `tanbus_tanex_vdutkt.e2` | 2048 | `38d99c23966b69440c8498c342a1486741f4d817` | no |
| `microtan.tanex.pgmtkt` | `tanbus_tanex_pgmtkt.e2` | 2048 | `93d205ffb07a339f801b9aa9469e069de321c41c` | no |
| `microtan.spinv.ic20` | `spinveti_spaceinv.ic20` | 2048 | `464be4082bd60d825c0c1e7ae033d7ab095c8e70` | no |

The MT009 monitor ROM is declared but not used: the key table in
`keyboard.cpp` implements its scanner as MAME does. The H2/E2 extension ROMs and the ETI Space
Invasion ROM are declared for completeness. `tanex_h2` maps BASIC (default), Microtanic FORTH or
the 2-Pass Assembler into the H2 C000-DFFF area (the 4K Assembler appears in both halves). `tanex_e2` maps Toolkit (default), HRG, Video
80/82 or PGM into E800-EFFF. A selected optional ROM that is absent causes the core to report the
missing firmware requirement and refuse to create the machine, in the same way as other selected
optional firmware.

## Controls

* **Keyboard** (MT009): every key is a controller button named `Key <legend>`: ESC, 1-0, `:`,
  `-`, NEW PAGE, RUB OUT, Up Arrow, Q-P, `[`, `]`, RETURN, BREAK, CTRL, ALFA LOCK, A-L, `;`,
  `@`, `\`, SHIFT (L), Z-M, `,`, `.`, `/`, SHIFT (R), LINE FEED, SPACE, and the numeric keypad
  `0 (KP)`-`9 (KP)`, `- (KP)`, `, (KP)`, `. (KP)`, ENTER (KP). `default_bindings()` maps them to
  the PC keyboard (letters and digits, Shift, Tab for the Up Arrow, Backspace for RUB OUT,
  CapsLock for ALFA LOCK, keypad keys for the keypad). Shift gives the shifted legend (`*` on
  `:` or the keypad etc.). ALFA LOCK starts on, so commands are capitals.
* **MT006 hex keypad**: `Key Hex 0`-`Key Hex F`, `Key Hex SHIFT`, `Key Hex LF DEL`,
  `Key Hex CR SP` (the two-letter legends are the keypad's own: `8 P`, `C M`, ...). Its on-screen
  layout is the 4 x 5 grid.
* **Joystick**: `P1 Up`, `P1 Down`, `P1 Left`, `P1 Right`, `P1 Fire 1`, `P1 Fire 2` (TANEX VIA 0
  port A).
* **Tape**: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`,
  `Record Tape`.
* **Power**: `Reset` and `Power`.

The on-screen keyboard uses the MT009's physical rows (16-key top row, Q-P/[ ]/RETURN,
A-L/;/@/\, SHIFT-Z-M-SHIFT, CTRL/ALFA LOCK/BREAK/SPACE/LINE FEED) with the numeric keypad at the
right of the lower four rows, wide SPACE (5 units), SHIFT (2) and RETURN (2), and the microtan
keyboard style (`.osk.microtan`, 40 dp keys).

## Settings

Sync settings (fixed per session):

| Setting | Values | Default | Meaning |
|---|---|---|---|
| `model` | `mt65`, `micron` | `mt65` | the complete Microtan 65 or the Micron mini-motherboard |
| `tanbug` | `tanbug23`, `tanbug23p`, `tanbug31`, `tanbug3b`, `tugbug11`, `tanbug1` | `tanbug23` (`micron`: `tanbug1`) | the TANBUG ROM; Micron always uses its TANBUG V1 nibble ROMs |
| `tanex` | bool | true | TANEX board: 7K RAM, VIAs, ACIA, cassette, BASIC/Toolkit/XBUG ROMs |
| `tanex_h2` | `basic`, `forth`, `assembler` | `basic` | H2 socket: Microsoft BASIC, Microtanic FORTH or the 2-Pass Assembler |
| `tanex_e2` | `toolkit`, `hrg`, `vdu`, `pgm` | `toolkit` | E2 socket: default Toolkit, or the HRG/VID/PGM toolkit optional firmware |
| `ram` | `39K`, `None` | `39K` | TANRAM board at &2000-&BBFF (not fitted on the Micron) |
| `sound` | `AY`, `None` | `AY` | Bulldog sound board, two AY-3-8910s (not fitted on the Micron) |
| `keyboard` | `mt009`, `mt006` | `mt009` | ASCII keyboard or hex keypad |
| `accelerate_loaders` | bool | true | XBUG cassette wait loop acceleration |

Cosmetic settings: `phosphor` (`White`, `Green`, `Amber`), `volume` (0-100, default 75).

## Media

| Slot | Extensions | Queue | What it does |
|---|---|---|---|
| `snapshot` | `.m65`, `.dmp` | no | apply a Microtan DMP/M65 snapshot at insertion |
| `program` | `.hex` | no | parse an Intel HEX or Zillion hex program and start at its `G` address |
| `tape` | `.wav`, `.csw` | yes | cassette through the TANEX VIA 0 tape interface |

The tape deck plays the image's pulses at the ROM's own loader speed; loader acceleration skips
waiting in XBUG's CB2 poll loop while clocking VIA 0's timers through the skipped cycles, so the
ROM measures the same pulse widths. BASIC's `SAVE` answers `FAST?` (Y/N) and `FILENAME?` then
records to the tape; `LOAD` asks `FAST?`, `EXAM?`, `FILENAME?`. The recorded tape exports as CSW
from `MediaBay::written()`.

## Tests and results

`src/cores/microtan/tests/microtan_tests.cpp` (tag `[microtan]`, local-file cases say
`(local)`): 11 test cases, 339 assertions, all passing against the local firmware and media:

* both models boot TANBUG and start BASIC in a controller-typed test printing `42`;
* each TANEX H2 and E2 choice maps its optional ROM where the CPU sees it (C000 or E800); the
  default BASIC/Toolkit choice has the same digest as before the setting, and a missing optional
  ROM is reported;
* TANBUG V2.3, V2.3 patched, V3.1 and TUGBUG V1.1 boot to their monitors, the bare machine /
  no-RAM / no-sound settings boot, and the MT006 keypad types `12` on a bare Microtan;
* MT009 on-screen keyboard has the 72 keys in 5 rows, every control exists, and the default
  bindings resolve;
* MAME `Astro Fighter.m65`, TOSEC `[M65]` Moon Cresta and TOSEC `[HEX]` Breakout load; the
  breakout test sees its `VERSION 1 OR 2?` prompt, and the snapshot tests check the lit picture;
* character and chunky graphics draw in the 384 x 312 frame with a black border (a synthetic
  `.hex` program turns chunky on for one cell and off for the next);
* sound: the &BC04 1-bit latch and the AY board produce non-zero audio, and with `sound=None` an
  AY-only program is silent;
* BASIC `SAVE` to a blank tape, Stop Tape, export CSW, load on a fresh machine and `RUN` prints
  `42`;
* MAME `pgmdemo.wav` loads (answer `FAST? Y`) and the accelerated load (179 frames) gives byte
  identical RAM to the real-time load (816 frames, tape 16.87 s) across &0000-&BBFF;
* savestates replay to the same digest and state for both models; debug services (domains,
  disassembler, trace, exec/port-write/ram-access hooks) work.

Visual checks: `vitrine-cli run --core microtan --frames 300 --dump ...png` shows TANBUG and the
prompt glyph in the black-bordered 256 x 256 area; `--dump` WAV of 600 frames is 11.98 s
(50.08 Hz). Astro Fighter, Moon Cresta and Space Invasion snapshots show their chunky-graphics
title screens; Breakout shows its menu. `--frames 600` gives the expected 12 s at 50 Hz.

## Open items

* **ETI Space Invasion (`spinveti`)** is not a model: its ROM and character ROM are declared, but
  its custom keyboard device is not in the reference sources; the TOSEC/TOSEC snapshot of Space
  Invasion runs on `mt65`.
* **Microtan 6809 System (`mt6809`)** is out of scope (the 6809 core is not used here).
* **TANBUG V3B (MPVDU)** needs the MPVDU display board, which is not emulated: selecting it
  leaves the picture blank.
* **High-resolution graphics card (`tanhrg`)** is not implemented.
* **The `.A` XBUG/assembler tape file format** (e.g. TUGPRO.A) is not loaded by BASIC (BASIC
  appends `.B`); BASIC's `.B` files and the XBUG tape routines load and save.
* **Microtan bus slot devices** other than TANEX, TANRAM and Bulldog (spare RAM/ROM boards, RTC,
  MPVDU, VID8082, TUG boards) are not modelled.
* **The 6551 ACIA** is the shared register-only model (no baud timing or serial medium); its
  status is 0x10 as supplied, which makes TANBUG V2.3's reset probe clear its keypad flag when a
  TANEX is fitted.
* **MT006 keypad with TANEX fitted**: TANBUG V2.3 disables its own keypad scanner when its ACIA
  probe sees no DSR/DCD; games and snapshots read the keypad directly and work with the option.
  On a bare machine the keypad drives TANBUG's prompt.
* The `mt65_rom` software-list alternatives (patched BASIC, DASM, dvword, e2prog, xbug 53, etc.)
  are not exposed as selectable ROM images; only the default TANEX ROM set is used.
* Snapshot M65 format is implemented from MAME's layout (16-byte &BFF0 block, only the first four
  written); no local M65-format file exercises it (local snapshots are all 8263-byte DMP).

## Decisions

1. **BASIC on the Micron** (`2026-12-19`): TANBUG V1 has no `BAS` command; TANBUG V2.3's `BAS`
   jumps to the TANEX BASIC cold start at &E2ED. On the Micron the XBUG monitor's `GE2ED` does the
   same and is what the BASIC test types. The `BAS` command is used on the Microtan 65.
2. **Memory sizes and boards** (`2026-12-19`): RAM is a 39K TANRAM board fitted or not (the 7K
   TANEX RAM comes with `tanex`); the Micron has neither TANRAM nor sound-board slots, matching
   MAME's `micron` machine config, which removes slots 0-7 and the expansion slot.
3. **TANBUG V3B** (`2026-12-19`): kept in the `tanbug` setting because MAME offers the ROM, but
   it writes MPVDU registers (&B800, &A7FE, &A640) and cannot display without the MPVDU board.
4. **M65 snapshot's 16-byte I/O block** (`2026-12-19`): followed the format's size equation and
   skip all 16 bytes, writing only the first four through the BFFx latch; MAME's copy loop
   increments its cursor only for the first four while its size check reserves sixteen.
5. **Zillion `.hex` parsing** (`2026-12-19`): token-based rather than MAME's `sscanf` so labels
   that begin with a hex digit (e.g. `docr:`) do not become extra data bytes; the first `G`
   line sets the start address and data fills &0000-&1FFF as MAME's quickload does.
6. **1-bit sound** (`2026-12-19`): &BC04 is taken as bit 0 of the latch (MAME's Space Invasion
   sound byte); the cassette EAR/PB7 is monitored through a beeper as MAME routes the cassette to
   the speaker.
7. **Loader acceleration** (`2026-12-19`): only XBUG's CB2 wait loop at &F541 is accelerated:
   the tape is moved to one cycle before the next edge while VIA 0's timers are clocked through
   the skipped cycles, so the ROM measures the same pulse widths. The frame stays 14,976 cycles.
8. **MT006 keypad** (`2026-12-19`): the MAME MT006 matrix and TANBUG's keypad scanner are kept;
   TANBUG's ACIA probe disables its keypad flag with the shared 6551 status, so the keypad typing
   test runs on a bare machine.
9. **Video**: power-on RAM is zero and video RAM is spaces (deterministic blank screen rather
   than MAME's random video RAM); the 256 x 256 area is centred in the 384 x 312 border; white
   is the default phosphor with green/amber as cosmetic options.
10. **TANEX H2/E2 selection** (`2026-12-19`): the H2 choices preserve BASIC at C000-DFFF by
    default, replace it with FORTH's two halves or the 4K 2-Pass Assembler, and the E2 choice
    replaces the Toolkit at E800-EFFF. These are MAME's tanex board choices; the defaults leave
    existing movies and states unchanged. Starting each ROM (MAME's usage notes give `GC000` and
    `GE800`) is not tested.
