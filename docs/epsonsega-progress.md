<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Epson HX-20 and Sega AI Computer: progress

Working notes for the branch `cl/epsonsega`; removed in its last commit.

## Done (2026-12-23)

Reading only: the briefs, MAME's drivers and part of the core contract. No code is written and no build has been asked for.
MAME's sources are in the scratch folder's `mame/` (fetch them again if it was cleared).

## Found

- No other `cl/` branch has a uPD7227, uPD7759, Epson M-160 or TF-20: they are new here.
- Here already: `cpu/m6801` (`M6801<Link, true>` is the HD6301V1), `cpu/v30` (`V20<Link>`), `rtc/mc146818`, `video/v9938`,
  `sound/sn76489`, `sound/ym2151`, `io/i8251`, `io/ppi8255`, `io/i8253`. cl/japan68 also changes `cpu/m6801` (MC6800, MB8861).
- cl/smallmix's `src/cores/m100/m100.cpp` is the closest model for a portable machine with an LCD.
- HX-20: MAME's `src/mame/epson/hx20.cpp`, `src/devices/bus/hx20/*`, `machine/epson_m160`, `video/upd7227` are BSD-3-Clause
  (Curt Coder), and mark the HX-20, its European version, the CM6032 and the CM6127 as working. `bus/epson_sio/tf20.cpp` and
  `pf10.cpp` are GPL-2.0-or-later (Dirk Best). The microcassette's reel sizes and wind speed are estimates there.
- Sega AI: MAME's `segaai.cpp`, `bus/segaai/*` and `sound/upd7759` are BSD-3-Clause. The driver is marked not working: its
  software list says no tape title is supported, and Pinpon Music Rhythm and Melody have no sound and can't start a game.
- Local files (`tests/data/local/epsonsega`): ROMs of all four HX-20 models, the TF-20, PF-10, Sega AI and its Sound Box;
  two HX-20 option ROMs (Forth, which needs ROM 1.0, and SkiWriter); the Sega's cards and tapes (FLAC, narration on the left
  channel, data on the right). Not dumped, by the list: the tapes of Eigo no Uta 1 and 2.

## Next

1. Read `src/cores/shared/*.h`, `src/devices/cpu/m6801/m6801.h` and the rest of cl/smallmix's `m100.cpp`.
2. Write `devices/video/upd7227` and `devices/printer/epson_m160` with tests, then `src/cores/hx20`: two HD6301s, LCD, keyboard, clock,
   speaker, option ROM; then the microcassette, ROM cartridge and TF-20.
3. Write `devices/sound/upd7759`, then `src/cores/segaai`: boot and cards first, then the tapes.
4. Ask for the first build when both machines' first stages are written.

## Open questions

- What the Sega's 8255 port B bit 7 is during tape reading: MAME doesn't know. Eigo de Game 2's card reads it at A11EA and A120C.
- HX-20 software on tape or disk: none is in the local folder, and none has been looked for yet.
