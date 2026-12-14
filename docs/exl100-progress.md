# Exelvision EXL 100 / Exeltel core — progress log

Checkpoints in order: what was done, the command and its result, and what is next.

## 2026-12-14 — start

- Read the binding brief, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, the reference MAME
  sources in `G:/Repos/vitrine-wt/tools/newcores/ref/exl100/mame/` (`exelv.cpp`, `tms7000.*`,
  `tms7000op.cpp`, `7000dasm.*`, `tms3556.*`), and the existing TI-99, MSX and MTX cores/devices.
- Firmware SHA-1s computed with `sha1sum` in `tests/data/local/firmware/exl100/`:
  `exl100in.bin` 98a07297dcdacef41c793c197b6496dac1e8e744 (2048),
  `exl100_7041.bin` b71d545664a974d8ad39bdf600c5b9884c3efab6 (4096),
  `exeltel_7040.bin` 442a852eb68ef78974733d169084752a131de23d (4096),
  `exeltel_7042.bin` 8452849df7eac8a89cf03ee98e2306047c1c4c38 (4096),
  `exeltel14.bin` 2cb4c784fba3aec52770999bb99a9a303269bf89 (65536),
  `amper.bin` 3bff16542f8ac55b9841084ea38034132459facb (65536),
  `cm62312.bin` 03863087a071b8f22d36a52d18243f1c33e17ff7 (16384).
- Next: port the TMS7000 CPU device and its disassembler, then add tests and build.

## 2026-12-14 — CPU, VDP and first boot

- Added `src/devices/cpu/tms7000/` (template on the bus link, runtime family variant, timers, ports,
  INTERRUPT1/3 + pulse/HOLD_LINE, LVDP, disassembler) and `tests/tms7000_tests.cpp`: 8 cases, 89
  assertions pass (`vitrine_tests "[tms7000]"`).
- Added `src/devices/video/tms3556/` (336x252 picture, text/bitmap/mixed, 313-line 50 Hz frame) and
  `tests/tms3556_tests.cpp`: 6 cases, 67 assertions pass (`vitrine_tests "[tms3556]"`).
- Added the `exl100` core (`src/cores/exl100/`): two TMS7000s in lockstep at 2.4576 MHz, 49152
  cycles/frame, the two mailbox latches, TMS3556 ports, TMS5220 via `Tms5220Clocked`, cassette,
  keyboard IR transmitter ported from MAME's `timer_k`, cartridge and Exeltel system ROM mapping.
- Fixed two TMS7000 bugs found in boot traces: `DECD` must use MAME's 32-bit underflow carry, and the
  TMS5220 port bits are the raw/inverted pins the ROMs expect (bit 7 = busy `/READY`, bit 3 = `/INT`).
- EXL 100 + ExelBASIC cartridge reaches its prompt (`RADIAN` in the top bar, cursor at bottom left)
  and the `[exl100]` test types `PRINT 6*7` through the controller keys and reads `42` from VRAM.
- Exeltel still stops before its screen: its system ROM resets the I/O CPU and loops waiting for the
  I/O CPU's `code 8`; the I/O CPU streams its startup speech buffer and has not settled. Next task:
  finish the common-core requirements (sound length, tape, video test, savestate/determinism, docs),
  then come back to Exeltel if time.

## 2026-12-14 — core, media, tests and docs

- Added the Exelvision K7 reader (`src/cores/exl100/k7_format.*`): derived the format from a TOSEC
  K7/WAV pair (MSB-first bytes, two cycles of 1225 Hz for 0 / 2450 Hz for 1, four alternating
  half-periods of 1429/714 tape T-states) and verified the 6,278 decoded bytes match K7 exactly.
- Fixed `Cassette::input` to call `TapeDeck::ear_bit` (the signal had not been advancing).
- Tape tests now load Horloge and Crocodiles from K7 through ExelBASIC's `LOAD"1"` loader and the
  ExelBASIC program from a WAV; Tennis title screen runs from a cartridge; 600 frames = 576,000
  stereo frames = 12.0 s at 48 kHz.
- Diagnosed Exeltel's black screen: the main system ROM compares the 1270-byte block fetched from
  the I/O CPU (TRAP 13 / command 0x0B) at 0xC380-0xC389 with its signature at 0x21AB; the MAME
  BAD_DUMP TMS7042 ROM gives different bytes, so the ROM resets the I/O CPU forever. Recorded as an
  open item; no ROM hack. Spanish BIOS also does not boot with the local image.
- Extended `exl100_tests.cpp` to 12 cases (ExelBASIC `PRINT 6*7`=42, Exeltel CPU/speech, keyboard
  rows, video/services, debug hooks, savestate replay, audio length, K7 Horloge, K7 Crocodiles, WAV
  ExelBASIC, Tennis cartridge graphics, metadata/media queue): all pass.
- Frontend: `exl100` key size, `.osk.exl100` theme style, TV bezel. Docs and licences: device
  READMEs, `docs/exl100.md`, index row, THIRD-PARTY-NOTICES rows, MAME licence files.
- Shared change: only the compatible non-const `Tms5220Clocked::chip()` accessor; device tests and
  `[allcores]`/`[osk]` pass.
