# TVC core progress log

Worker: Vitrine contributors; branch `ds/tvc`; 2026-12-18.

## Checkpoints

1. **Study** — read MAME `tvc_a`, `tvc_cas`, `tvc_dsk`, `hbf`, `mc6845` references and shared
   devices; found the reference tree lacks the main TVC machine driver (the fetched `tvc.cpp` is
   the expansion-bus file), so the machine was derived by disassembling the firmware ROMs.
2. **Hardware reverse engineering** — Z80 memory paging via port &02 (page0 ROM/RAM, page1 RAM,
   page2 VRAM/RAM, page3 ROM/RAM/HBF/cart), CRTC setup (100x314 characters, 64x60 display,
   4 scanlines, 512x240 visible), VRAM layout (64 bytes/line, two bytes per glyph row, high
   nibbles combine), 2/4/16-colour formats, palette spread and border, sound registers and
   interrupts, keyboard matrix/IRQ scan, boot wait-for-key, fonts (10-byte BASIC 1.2/RU, 9-byte
   BASIC 2.x).
3. **Core** — created `src/cores/tvc/{tvc.h,tvc.cpp,keyboard.h,keyboard.cpp,cassette.h,
   cassette.cpp,hbf.h,hbf.cpp,README.md,tests/tvc_tests.cpp}`, registered in
   `src/cores/CMakeLists.txt`, `src/cores/registry.cpp`, `tests/CMakeLists.txt`.
4. **Boot and typing** — all four models boot; Space leaves the banner; PRINT 6*7 gives 42 on
   tvc64/tvc64p/tvc64pru; determinism/state/audio-length tests pass.
5. **Video** — fixed 16-colour decode to alternating pixel bits; switched to CGA RGBI and white
   text/default palette via port &59 bit 6; verified GRAPHICS 2/4/16, PLOT, POKE 2895 border in
   dumped PNGs; added automated framebuffer test.
6. **Sound** — found the tone/IRQ timers were decremented once per instruction instead of per
   CPU cycle (loader HALT timing was wrong); rewrote `sound_tick` to advance in T-states with
   per-event synth deltas. BASIC OUT 4/5/6 now produces non-silent audio (test added).
7. **Cassette load** — implemented MAME `.cas` waveform; a real TOSEC game (`Lift`) loads via the
   ROM `load` command and reaches its title screen. Investigated the ROM loader's narrow
   calibration window (`F7A1` average vs `F7B2` 1024-sample check); raised the synthetic leader
   (predata) from 2128 to 2284 Hz so the threshold sits safely between bit0 and bit1.
8. **Cassette SAVE** — Record Tape arms `TapeDeck::record`, port &00 bit 5 feeds
   `record_level`, Stop Tape closes the block and `written()` exports CSW; added test checking
   recording flag and CSW signature. SAVE-then-LOAD replay of the recording is an open item
   (see `docs/tvc.md`).
9. **Cartridges and HBF** — cartridge page mapping test (synthetic 8K image) passes; HBF class
   implements banked ROM/RAM page, WD1793 ports and 360K/720K raw disk load/write-back; tests
   added (Hbf unit and session with HBF fitted + two drive slots).
10. **Frontend/docs/licences** — added `.osk.tvc` style, 44dp key size, TV bezel choice for
    `tvc`, `docs/tvc.md`, this log, docs index rows, decisions log row 40,
    `THIRD-PARTY-NOTICES.md` row and `licenses/MAME-tvc-BSD-3-Clause.txt`.
11. **Verification** — `./scripts/build.ps1 -NoTest -Target vitrine_tests` (exit 0);
    `vitrine_tests.exe "[tvc]"` — 11 test cases, 300 assertions, all passed (about 108 s).

## Open / next

* Fix the recorded-SAVE LOAD round trip (ROM calibration margin for the recorded waveform;
  bytes/levels/order are captured correctly).
* Try a local HBF/DOS disk image for disk boot and DOS SAVE/LOAD; otherwise keep the formatted
  disk unit test.
* Loader acceleration (no-op setting not offered) and a verified TVC keyboard photograph for the
  OSK/default bindings.
* Joystick bit wiring confirmation against hardware.
