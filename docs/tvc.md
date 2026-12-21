# Videoton TV-Computer (`tvc`)

## Status

The core boots and runs BASIC on all four models (TVC 64 with BASIC 1.2, TVC 64+ with BASIC 2.1
and 2.2, and the Russian TVC 64+ clone), draws the 6845 video in 2, 4 and 16 colours with the
palette and border, makes sound through `StereoSynth`, accepts the matrix keyboard and two
joysticks, loads TOSEC `.cas` games, records BASIC `SAVE` output to a tape block and CSW image,
maps cartridges, and carries the HBF interface (WD1793, four ROM choices, formatted 360K/720K disk
images). Sector reads are paced at the disc's byte time.

**Open items**

* **SAVE-then-LOAD round trip:** `SAVE` captures the ROM's own FSK waveform and `written()` exports
  it as CSW, but replaying that recording through the ROM's `LOAD` does not yet decode reliably.
  The ROM's calibration loop demands 1024 consecutive edge-duration samples within two counts of
  the leader average; in this emulation the leader/check measurements land near the window edge
  and the recording decodes a few bits wrong. TOSEC `.cas` loading works because its longer leader
  gives the calibration loop more attempts. The recorded block and its CSW export are otherwise
  intact (bytes, levels, order).
* **HBF disks:** no local HBF/TVC-DOS disk image is present, so disk boot and DOS file
  SAVE/LOAD are not exercised. The HBF page, ROM banking, RAM mirror, WD1793 ports and a
  formatted-blank-disk load/write-back test are covered at unit level.
* **Loader acceleration** is not implemented (no setting is offered).
* **On-screen keyboard:** the real-row layout and legends were reconstructed from the matrix and
  firmware tables, not from a verified photograph; the accented-key `default_bindings()` are
  reasonable guesses.
* **Joysticks:** the two-port bit wiring on ports &59/&5B is derived from firmware and not
  confirmed against hardware.
* **Sound:** MAME's `tvc_a.cpp` itself notes the tone generator is imperfect (its stream update
  does not advance `m_incr` when disabled); the core follows MAME's register, pitch, enable and
  interrupt behaviour.
* **Cassette leader:** the generated `.cas` leader is 2284 Hz instead of MAME's 2128 Hz (and the
  recorded SAVE leader is not adjusted; see above) to sit safely between the two data-bit
  frequencies for the ROM's marginal calibration. Data-bit frequencies are MAME's (1812/2577 Hz,
  sync 1359 Hz).
  **Both of these point at the core's timing, not the tape** (review, 2026-12-18): the ROM times the leader with its
  own loop and sets its bit threshold from that, so a correct 2128 Hz leader landing a count off means the Z80's or
  the interrupt timer's timing here differs from the machine's by a few per cent. The 2284 Hz leader is a
  workaround; finding that timing error should let the leader go back to 2128 Hz and the SAVE round trip load.

## Machines

`model` sync setting (per model defaults not split):

| Setting | Model | Firmware |
|---|---|---|
| `tvc64` | TVC 64, BASIC 1.2 (1985) | D4 lower 8K, D3 upper 8K, D7 extension/boot 8K |
| `tvc64p` | TVC 64+, BASIC 2.2 | D6 lower, D4 upper, D7 extension |
| `tvc64p21` | TVC 64+, BASIC 2.1 | D6 lower, D4 upper, D7 (uses the 64+ set's D7) |
| `tvc64pru` | Russian TVC 64+ clone | own D6/D4/D7 |

## Hardware as emulated

* **CPU and paging:** Z80 at 3.125 MHz. Port &02 is the memory page register: page 0
  (&0000-&3FFF) is main ROM (bit 4 = 0) or RAM bank 0 (bit 4 = 1); page 1 (&4000-&7FFF) is RAM
  bank 1; page 2 (&8000-&BFFF) is RAM bank 2 (bit 5 = 1) or video RAM (bit 5 = 0); page 3
  (&C000-&FFFF) with bit 6 = 1 is main ROM (bit 7 = 0) or the low 8K ROM at &C000 plus the
  extension ROM at &E000 (bit 7 = 1), and with bit 6 = 0 is RAM bank 3 (bit 7 = 1), the HBF
  expansion page (bit 7 = 0, bit 5 = 1) or the cartridge page (bit 7 = 0, bit 5 = 0).
* **Video:** shared `Crtc6845` (Type 0) at a 1.5625 MHz character clock, 100 characters/line,
  314 lines, 64 displayed characters, 60 displayed rows, 4 scanlines per row: a 512 x 240 visible
  raster in a 640 x 288 frame at 49.76 Hz (PAL 50 Hz). Mode port &06 bits 0-1: 0 = 2 colours
  (1 bpp, 8 pixels/byte, 64 columns), 1 = 4 colours (2 bpp, 4 pixels/byte, 32 columns, the boot
  and BASIC default), 2 = 16 colours (4 bpp, 2 pixels/byte, each pixel's four bits alternate in
  bits 7,5,3,1 / 6,4,2,0, 16 columns). Palette ports &60-&63 store four colour codes as bits
  6,4,2,0; the 16 colour codes are CGA-style RGBI (blue bit 0, green bit 1, red bit 2,
  intensity bit 3, AA/FF levels). Border port &00, colour code = (port 0 >> 1) & 0xF (written by
  the IRQ handler from the ROM variable &0B4F; BASIC's `BORDER` was not recognised in this ROM
  and `POKE 2895,n` sets it). The boot palette is selected from the ROM table by port &59 bit 6
  (left low for the white-on-black BASIC palette).
* **Sound:** the TVC's own tone generator (MAME `tvc_a.cpp`): ports &04 pitch low, &05 pitch
  high nibble + bit 4 tone enable + bit 5 interrupt enable, &06 volume bits 2-5 and mode bits
  0-1. pitch = (port4 | port5 << 8) & 0xFFF; frequency = 195312.5 / (4096 - pitch); square
  wave half-period 8 * (4096 - pitch) CPU cycles, interrupt period 16 * (4096 - pitch). Output
  goes through `StereoSynth` (volume setting 0-100, default 75). The tone timer and interrupt
  timer advance per CPU cycle so the ROM's `SAVE`/`LOAD` HALT timing is right.
* **Keyboard and joysticks:** 10 x 8 matrix, port &03 low nibble selects the row, port &58 reads
  active-low columns. Accented glyphs and Hungarian QWERTZ legends come from the firmware tables
  at D7 &D7BF-&D8FE. Modifiers: Shift, Ctrl, Alt, Shift Lock; F1-F6, arrows, INS/HOME/CLR/DEL/ESC;
  joysticks are read from port &5B bits 4-5 for the two fire buttons (up/down/left/right are in
  the matrix row 8 as the machine's own joystick keys). Port &59 bit 5 is cassette EAR, bit 4
  low lets the IRQ keyboard/extension scan run; port &5A reads the expansion slot ID (&02 when
  HBF is fitted, else &FF).
* **Cassette:** TOSEC `.cas` (0x90-byte header, type/size/autostart, 512-byte data sectors with
  CRC) is turned into the MAME `tvc_cas.cpp` FSK waveform (0x90 header, 10240-cycle leader, sync,
  header; 5120 leader, data sectors). Port &00 bit 5 is the tape output for recording: `SAVE`
  toggles it, the deck records the levels, and `written()` exports CSW. `Record Tape` arms
  recording, `Stop Tape` closes the recorded block, `Rewind`/`Play` are the transport controls.
* **Cartridges:** 8K (mirrored through 16K) or 16K `.bin`/`.crt` at the cartridge page; reported
  through `CartridgeInfo`.
* **HBF:** 16K expansion page (first 4K a bank of its 16K ROM selected by port &18 bits 4-5, the
  rest 4K mirrored RAM) and a shared WD1793 at ports &10-&1B (FDC registers, status, write ROM
  bank), two 5.25 inch drives, 80-cylinder 9-sector 512-byte MFM (360K single-sided or 720K
  double-sided). `hbf_rom` selects hbf.rom, UPM, TVC-DOS 1.1 or DOS 1.2.

## References and licences

* Ported MAME sources (BSD-3-Clause, notice first in each file): `tvc_a.cpp/.h` (Sandro Ronco),
  `tvc_cas.cpp` (Sandro Ronco), `tvc_dsk.cpp` (Olivier Galibert), `hbf.cpp/.h` (Sandro Ronco).
  See `licenses/MAME-tvc-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`.
* Shared devices used unchanged: `src/devices/cpu/z80`, `src/devices/video/crtc6845`,
  `src/devices/sound/synth/band_limited_synth.h`, `src/devices/storage/tape/...`,
  `src/devices/storage/floppy/controllers/wd1793`, `drives/floppy_drive.h`,
  `formats/disk_formats.h`.
* The TVC has no main MAME machine driver in the reference tree (the fetched `tvc.cpp` was the
  expansion-bus file); the memory map, CRTC setup, VRAM layout, video modes, palette, sound
  registers, keyboard scan and loader timing were derived from the dumped firmware and the above
  MAME devices/formats.
* Vitrine core sources are GPL-3.0-or-later.

## Firmware

Local files live in `tests/data/local/firmware/tvc/<MAME set>_<file>`; the firmware manager
resolves them by SHA-1. All are required by the models that use them.

| Requirement id | File | Size | SHA-1 |
|---|---|---|---|
| `tvc64.d4` | `tvc64_tvc12_d4.64k` | 8192 | `c333318c1c6185aae2d3dfb86d55e3a4a3071a73` |
| `tvc64.d3` | `tvc64_tvc12_d3.64k` | 8192 | `d9a1905cf55c532b3380c83158fb5254ee503829` |
| `tvc64.d7` | `tvc64_tvc12_d7.64k` | 8192 | `54b29c9ca9942f04620fbf3edab3b8e3cd21c194` |
| `tvc64p.d6` | `tvc64p_tvc22_d6.64k` | 8192 | `bdc7eda5fd53f806dca8c4929ee498e8e59eb787` |
| `tvc64p.d4` | `tvc64p_tvc22_d4.64k` | 8192 | `e5c8a6db506836a327d901387a8dc8c681a272db` |
| `tvc64p.d7` | `tvc64p_tvc22_d7.64k` | 8192 | `abf119cf947ea32defd08b29a8a25d75f6bd4987` |
| `tvc64p21.d6` | `tvc64p_tvc21_d6.64k` | 8192 | `7b27a91504dd864170451949ada5f938d6532cae` |
| `tvc64p21.d4` | `tvc64p_tvc21_d4.64k` | 8192 | `c8ca8d5a4d092604de01e2cafc2a2dabe94e6380` |
| `tvc64p21.d7` | `tvc64p_tvc22_d7.64k` | 8192 | `abf119cf947ea32defd08b29a8a25d75f6bd4987` |
| `tvc64pru.d6` | `tvc64pru_tvcru_d6.bin` | 8192 | `9bebb6c8f03f9641bd35c9fd45ffc13a48e5c572` |
| `tvc64pru.d4` | `tvc64pru_tvcru_d4.bin` | 8192 | `665a1b8c80b6ad82090803621f0c73ef9243c7d4` |
| `tvc64pru.d7` | `tvc64pru_tvcru_d7.bin` | 8192 | `c49662af9f6653347ead641e85777c3463cc161b` |
| `tvc_hbf.basic` | `tvc_hbf_hbf.rom` | 16384 | `96c4154c04086c537ae1272fe051a256d2f5be3f` |
| `tvc_hbf.upm` | `tvc_hbf_d_tvcupm.128` | 16384 | `f92df6074b07f5f19e8c96ff1315da0cfeec9f74` |
| `tvc_hbf.tvtdos11` | `tvc_hbf_d_tvcdos.128` | 16384 | `07bf39b633a564f98dd4b2e93bd889501b341550` |
| `tvc_hbf.dos12` | `tvc_hbf_d_dos12.128` | 16384 | `2fa44ad089a51f453b580e0b13e3be96a0f14649` |

The TVC 64+ BASIC 2.1 uses the 64+ set's D7 (`tvc22_d7.64k`) because no separate 2.1 D7 dump is
present.

## Controls

* **Keyboard:** `Key 1`..`Key 0`, `Key A`..`Key Z` (QWERTZ layout), `Key Comma`, `Key Period`,
  `Key Minus`, `Key Semicolon`, `Key At`, `Key Caret`, `Key Less`, `Key Backslash`,
  `Key Bracket Left/Right`, `Key Asterisk`, `Key Space`, `Key Return`, `Key Delete`,
  `Key Escape`, `Key Shift`, `Key Control`, `Key Alt`, `Key Shift Lock`, arrows,
  `Key Insert`, `Key Home`, `Key Clear`, `Key F1`..`Key F6`, `Key Extra`, and the Hungarian
  accented keys (`Key I Acute`, `Key O Acute`, `Key O Diaeresis`, `Key U Diaeresis`,
  `Key E Acute`, `Key U Double Acute`, `Key A Acute`, `Key O Double Acute`, `Key U Acute`).
  `default_bindings()` maps them to the PC keyboard; on-screen keyboard shape `tvc` (`.osk.tvc`).
  The firmware waits for a key press after the banner before BASIC starts; in the emulator press
  Space (or any key).
* **Joysticks:** `P1/P2 Up/Down/Left/Right/Fire`.
* **Tape:** `Play Tape`, `Stop Tape`, `Rewind Tape`, `Next Tape Block`, `Prev Tape Block`,
  `Record Tape`.
* **Power:** `Reset`, `Power`.

## Settings

* Sync/`model`: `tvc64` (default), `tvc64p`, `tvc64p21`, `tvc64pru`; `hbf` (bool, default off);
  `hbf_rom`: `basic` (default), `upm`, `tvtdos11`, `dos12`.
* Devices/`volume`: 0-100, default 75.

## Media

* Slot 0 **Tape**: `.cas` (TOSEC/MAME), `.wav`, `.csw`, `.tzx`; SAVE recordings export `.csw`.
  TOSEC media root used in tests:
  `tests/data/local/tvc/tosec/Videoton/TV-Computer/...`.
* Slot 1 **Cartridge**: `.bin`, `.crt` (8K/16K).
* Slots 2/3 **Disk drive 1/2** (when HBF is fitted): `.dsk`, `.img` (360K or 720K raw).
  The machine boots normally when a disk is inserted; disk boot/DOS software is untested (no local
  image).

## Tests and results

Tests are in `src/cores/tvc/tests/tvc_tests.cpp` and skip when local firmware/media is absent
(names carry "(local)"):

1. every model boots, waits for a key and shows its prompt (4 models);
2. BASIC answers `PRINT 6*7` on TVC 64, 64+ and Russian;
3. determinism (save state at 150 frames, replay to 300);
4. state round-trips;
5. PAL field rate 49.0-50.5 Hz and 600 frames of audio about 12 s;
6. 2-, 4- and 16-colour modes draw with the border set from BASIC (framebuffer checks);
7. cartridge is visible at the cartridge page;
8. `SAVE` records a tape image that can be written back (CSW signature);
9. the HBF card banks its ROM and formats 360K/720K disks in memory;
10. the tone generator sounds (non-silent audio after port writes);
11. the HBF card fits two drives to the machine.

Commands and results (2026-12-18):

* `./scripts/build.ps1 -NoTest -Target vitrine_tests` — exit 0.
* `./build/win-msvc-debug/tests/vitrine_tests.exe "[tvc]"` — **11 test cases, 300 assertions, all
  passed**.
* Real TOSEC `Lift (198x)(Software in LUX)(hu).cas` loaded through the ROM loader after typing
  `load`: title screen "LIFT / Software in LUX / Printed by Zsolt Bertók / Irányítás
  joystickkal!" (CLI/Lua screenshots inspected; not part of the automated test set).
* BASIC `GRAPHICS 2`, `GRAPHICS 4`, `GRAPHICS 16`, `PLOT` and `POKE 2895,n` borders were inspected
  in dumped PNGs (readable small, normal and 4x-wide text in the three modes, border colours
  black/yellow/magenta/cyan).

## Decisions

* 16-colour mode stores two pixels per byte with alternating bit positions (bits 7,5,3,1 and
  6,4,2,0); derived from the ROM text plotting output and verified by rendering the boot prompt.
* Colour codes are CGA-style RGBI with the palette register's bits 6/4/2/0 spread over code bits
  3/2/1/0; border code is (port &00 >> 1) & 0xF.
* Port &59 bit 6 is left low (white-on-black palette table C9EE); bit 7 high and low nibble F.
* Sound timers advance per CPU T-state, not per instruction; the sound IRQ line is cleared on
  acknowledge (pulse behaviour), which lets the ROM's SAVE HALT timing produce the right FSK.
* The tone generator, CAS format, disk layout and HBF wiring follow MAME's BSD-3-Clause sources.
* The generated `.cas` leader frequency was raised from MAME's 2128 Hz to 2284 Hz for loader
  calibration margin (documented above).
* OSK `.osk.tvc` style and 44dp keys added in `ui/theme.rcss`/`src/frontend/ui.cpp`; the TVC uses
  the `tv` bezel in `src/frontend/app.cpp`.
