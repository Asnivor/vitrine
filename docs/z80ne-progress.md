# Z80NE core: progress log

Plan and progress for `src/cores/z80ne/` (Nuova Elettronica Z80NE, Italy, 1979). Model list:
1. `z80ne` - LX382 CPU, LX383/384 hex keypad and eight digits, LX385 cassette.
2. `z80net` - plus LX388 video (MC6847, 32x16, 512 bytes at EC00) and LX387 keyboard.
3. `z80netb` - plus 16K BASIC (LX548, EP548) in ROM.
4. `z80netf` (default) - plus LX390 floppy (FD1771, 4 drives) and 56K RAM; boot EPROM as a setting.
5. `z80neg` - later machine with the LX529 graphics card (SY6545, 40/80 columns, attributes, beeper).

## Plan

- [x] 1. Read references and existing cores; note hardware facts (this file, step 2).
- [x] 2. Core skeleton `src/cores/z80ne/`: `z80ne.cpp/.h`, panel (`panel.cpp/.h`), memory map, Z80 at 1.92 MHz, model `z80ne` boots EP382 monitor and draws its panel (digits + keypad).
- [x] 3. Video LX388 (`video.cpp/.h`): MC6847 32x16, 512 bytes EC00, port EB retrace; models `z80net`, `z80netb`.
- [x] 4. Keyboard LX387 (`keyboard.cpp/.h`): KR2376, port EA, on-screen keyboard in real rows, default bindings.
- [x] 5. Cassette LX385 (`cassette.cpp/.h`): UART (CDP1854/AY-3-1015 pins), 300/600/1200 baud, WAV/CSW load, recording, motor lines.
- [x] 6. Floppy LX390 (`floppy.cpp/.h`): FD1771 via WD1772 set_1771, 4 drives, IMD/DMK/DSK, write back, drive sounds/lights; model `z80netf` with boot ROM setting (EP382, EP548, EP390, EP1390, EP2390), 56K banking.
- [x] 7. Graphics card LX529 (first version, unverified attributes) (model `z80neg`): SY6545, 40/80 columns, attributes, PIOs, beeper, EP529/EP530/EP2390.
- [x] 8. Own test ROM `tests/roms/z80ne/` + pinned digests (5 cases pass) `tests/roms/z80ne/` + pinned digests.
- [x] 9. Unit and integration tests (`[z80ne]`: 7 cases pass) (`src/cores/z80ne/tests/`, tag `[z80ne]`): each part alone, states during tape load and disk read, `[local]` tests with real tapes and disks.
- [x] 10. Registration (CMake, registry, starts, loading, formats, recognise, monitors, docs): CMakeLists, registry.cpp, tests/CMakeLists, starts.txt / loading.cpp, recognise.cpp, formats.cpp, monitors.cpp, parts(), default_bindings(), firmware docs, README, docs/README.md, machine-checklist, site page.
- [x] 11. Media run: 27 tapes (tapebas parts 1-2, 25 BASIC programs on the 5.5K BASIC; bioritmi 3 parts not sequenced) and 73 disk images tried; tables in docs/z80ne.md: every local tape and disk for some seconds, look at pictures, list what fails and why; docs/z80ne.md and site/machines/z80ne.md.

## Log

### Step 1 (in progress)
References read: MAME driver `tools/newcores/ref/z80ne/z80ne.cpp` (preliminary; its LX390 bus inversion is wrong: the
ROMs write plain FD1771 commands 0x07/0x17/0x88/0xA8/0x1A), ep382/ep390/ep1390/ep2390 listings, magazine articles
73 (LX388 video) and 72 (LX387 keyboard), z80ne.com hardware and floppy-format pages.

Hardware facts recorded:
- Z80 1.92 MHz. EP382 monitor at 8000-83FF; its first 1K is mapped at 0000 at reset until the first read of 8000-83FF
  releases the 1K RAM at 0000-03FF.
- LX383: 1 kHz 4-bit scan counter; writes F0-F7 = 8 digits (active-low segments, F0 rightmost); reads F0 = scan
  counter low nibble + key bit 7 low = pressed + bit 4 = CTRL; write F8-NMI single step. Display multiplexed by the
  same counter: digit (counter & 7) lit with ram[counter & 7] ^ 0xFF.
- LX385: ports EE (UART data) and EF (status/control). Status bits: 0 OR, 1 FE, 2 PE, 3 TBMT, 4 DAV, 5 EOC, 6,7 = 1.
  Control: bits 1-0 (00 reset, 01 RDAV), bit 2 tx clock enable, bit 3 *TAPEA, bit 4 *TAPEB (active low).
  Tape modulation: 1 bit = 8 pulses of 2400 Hz, 0 bit = 4 pulses of 1200 Hz (1200 baud = 1 or 1/2 cycle). 16x clock.
- LX388: 6847; video RAM EC00-EDFF (32x16). Byte: D0-D5 character, D6/D7 mode: 00/10 alpha, 11 inverse alpha,
  01 semigraphics 6. Port EA = KR2376 code (bits 0-6) + strobe (bit 7). Port EB bit 7 = video retrace (1 = in
  vertical blanking, per ep390's waits).
- LX387: KR2376 standard, 8x11; shift = Shift or Shift Lock, control = Ctrl; Break keys -> NMI.
- LX390: FD1771 at D0-D3, D6 (drive bits 0-3, side bit 5; a write starts motor, deselects), D7 (data). No bus
  inversion. Boot ROM at F000-F3FF; boot copy of its first 1K at 0000-03FF until first I/O read (port D6 or the
  first instruction fetch). RAM 56K 0000-DFFF minus shadows. EP390 5.5K floppy BASIC: 40 tracks, 17 sectors of 128
  bytes, IDs 1-17. NE-DOS (EP1390/EP2390): 10 sectors of 256 bytes, IDs 0-9, directory track 17.
- LX529: PIOs at 80-8B, SY6545 at 8C/8D, attribute RAM at 8E, beeper at 8F.

Next: read board panel/drawing API and test-ROM harness; then write the core skeleton.

### Step 2-7 (code written, build not yet started)
Files written: `src/cores/z80ne/{z80ne.h,z80ne.cpp,panel.h,panel.cpp,video.h,video.cpp,cassette.h,cassette.cpp,floppy.h,floppy.cpp,keyboard.h,keyboard.cpp}`, tests in `src/cores/z80ne/tests/z80ne_tests.cpp`.
Test ROM sources in `tests/roms/z80ne/`: `body.asm` (shared by `monitor.asm` EP382 and `basic.asm` EP548), `boot.asm` (EP1390), `graph.asm` (EP2390), binaries assembled with `tools/testrom/asm.py`, plus our own `uart.wav`, `test.imd`, `font.bin` and `test.json` (digests not yet pinned).
Registration edits done: `src/cores/CMakeLists.txt`, `src/cores/registry.cpp`, `tests/CMakeLists.txt`, `tests/media/starts.txt`, `src/host/typing/loading.cpp`, `src/media/registry/formats.cpp`, `src/host/shelf/recognise.cpp`, `src/frontend/monitors.cpp`.

Next: wait for BUILD-READY, build vitrine_tests, fix compile errors, run the core's tests, look at pictures with vitrine-cli, pin test ROM digests.

### Step 8-10 (2026-12-29 afternoon)
Build `vitrine_tests` and `vitrine_cli` done (BUILD-READY appeared at 16:31). Fixed compile errors (CRTC type, missing include).
`[z80ne]` passes: 7 test cases, 3870 assertions. `[allcores]` host-name failures fixed with SDL key names; `[presets]`, `[starts]`, `[binds]`, `[testrom] allcores` pass. `[media]` is still running in the background.
Core bugs found by the runs and fixed:
- `z80netb` read/write of the LX388 video window was missing in the memory map.
- The LX383 scan counter must stop while the key it addresses is held (port F0 keeps showing that key until release); with MAME's free-running counter the monitor's key routine never returned. Verified: pressing Hex 5 inserts a 5.
- z80ne.com's NE-DOS ImageDisk files hold the directory track's data mark as ImageDisk's "deleted" (&F8); the FD1771 wants the NE-DOS &FA. The IMD loader turns FM deleted marks into &FA; disk27.imd then boots NE-DOS 1.5.
- LX529 picture rotated so the scan starts after HSYNC/VSYNC as a monitor shows it.
Test ROMs: monitor.bin (EP382), basic.bin (EP548), boot.bin (EP1390), graph.bin (EP2390) reassembled; `vitrine-cli test-rom tests/roms/z80ne --update` pinned digests; second run: 5 passed.
Tapes: all 25 BASIC program tapes load and run on the 5.5K tape BASIC (Z80NET, EP382 monitor -> basic 1' parte -> basic 2' parte -> ENG -> CLOAD -> RUN): screens saved in scratch and looked at (nim shows its board, buconero, cannibal etc. their titles). tapebas parts 1 and 2 load to "BASIC V 1.0".
Disks: batch of all 73 local disk images running through Z80NETF (EP1390) with Space.

### Final state (2026-12-29 evening)
- Fixed the LX529 PIO port A reads in bidirectional mode: port A reads return the plane byte at the CRTC update address; EP2390 boots and draws; Z80NEG boots NE-DOS G.1 from disk26.imd (ESC then a key) and shows the G.1 BASIC banner.
- Added the LX387 control-code table of z80ne.com for CTRL combinations (ESC on CTRL+[).
- Panel CTRL bit is read live (the pin, not downsampled).
- IMD loading turns ImageDisk deleted marks into the FD1771 &FA directory mark: disk27.imd and disk01/02/12/21/28 boot NE-DOS 1.5.
- Loading scripts updated: EP2390 mode (Ctrl+[, then Space) and EP390 (B, then 2 and Return).
- Results: vitrine_tests.exe [z80ne] 7 cases 3870 assertions passed; [allcores] 26917 assertions passed; [presets], [starts], [binds] passed; vitrine-cli test-rom tests/roms/z80ne 5 passed with digests pinned by --update. The media suite was started and stopped after about an hour under heavy load; not finished.
- Scratch pictures and logs deleted at the end.
