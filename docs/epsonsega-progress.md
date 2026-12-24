<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Epson HX-20 and Sega AI Computer: progress

Working notes for the branch `cl/epsonsega`; removed in its last commit.

## Done

- merge/night merged (`716248f`).
- HX-20: devices `video/upd7227` and `printer/epson_m160`, the core with every slot but the TF-20, tests, bezel, keys, cards, shelf,
  typing and docs. The first build was asked for at `a51d243`.
- Sega AI: `sound/upd7759`, `storage/tape/recording` (FLAC and WAV, both tracks), the 8251's receiving line, the core with cards,
  panel, speech and the tape drive, tests and docs (`docs/segaai.md`).

## Found

- No other `cl/` branch has a uPD7227, uPD7759 or Epson M-160: they are new here.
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

1. HX-20: read the build's results; run real programs (`tests/data/local/epsonsega/flashx20`).
2. Sega AI: read the build's results, then run every card and tape. The receiver, tried in Python first, reads every
   Kumon tape's directory with a good sum, and the bursts of the three English tapes that were tried.

## Open questions

- cl/z80lcd has a TF-20 answered by messages for the PX-4 and PX-8 (`cores/shared/epson_drives.h`), which names the HX-20 too: use
  it here once both are merged. The real one's ROM and boot disk are in `tests/data/local/hx20`.
- Neither core has a test ROM of our own yet (`tests/roms/missing.txt`), and both stay in `docs/remaining-machines.md` until they
  run.
- HX-20 software on tape or disk: none is in the local folder. The listings in `flashx20` go in by the serial port.
