<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC-10 core progress log

- 2026-12-14: started. Read the brief, CLAUDE.md, code-style, licensing, MAME mc10/m6800/m6801/coco_cas refs, dragon and atom cores, mc6847/tape/synth APIs. Firmware SHA-1s: mc10_mc10.rom 4afff2b4c120334481aab7b02c3552bf76f1bc43, mc10_alice_alice.rom c2166b91e6396a311f486832012aa43e0d2b19f8. Next: M6801/MC6803 device.
- 2026-12-14: M6803 device done (`src/devices/cpu/m6801/`, tests `[m6801]` all pass: 370 assertions). MC-10/Alice core boots to Microcolor BASIC on both models, PRINT 6*7 answers 42 on both, determinism test passes for MC10 4K/20K and Alice 4K, debugger services test passes, picture dumped and inspected (720x240 NTSC / 720x280 PAL, green screen dark text, black border), WAV length checked (60 frames -> 1.001 s at 59.92 Hz, 1.191 s at 50.3 Hz). Next: fix test string, then tape CLOAD (TOSEC C10/WAV), loader acceleration, recording, graphics modes, UI/OSK styles, docs/licensing.
- 2026-12-14: added the ported MAME coco_cas tape reader (`src/cores/mc10/tape.*`: block finder, &55 leader,
  &55/&3C sync, 1200/2400 Hz tones, 1 s silence before name/first blocks), loader acceleration at ROM &FF22 with
  exact poll-loop simulation (same-memory test compares the loaded program region of Breakout accelerated vs real
  time: 411 assertions in 14 [mc10] tests all pass), CSAVE recording round-trip test (blank tape -> CSave -> CLoad
  -> RUN prints 42), Ascend C10 CLOADM/EXEC 20480 on 20K, TOSEC WAV loading, Alice Breakout CLOAD/run, sound and
  OSK tests. UI touch points added (`kKeySizes` mc10/alice, `.osk.mc10`/`.osk.alice`, TV bezel for mc10), docs
  (`docs/mc10.md`, index rows), MAME license/notice row, and MAME-derived notices on machine.cpp/keyboard.cpp.
  CLI 600-frame dumps checked: MC-10 WAV 10.013 s, Alice 11.922 s. `[allcores]` and `[m6801]` pass. Next: full
  ctest suite.
- 2026-12-14: final checks. `[m6801]` 370 assertions / 5 cases, `[mc10]` 411 / 14, `[allcores]` 1598 / 1,
  `[osk],[mc6847]` 2135 / 5 all pass; `vitrine_cli` smoke run works and `firmware --core mc10` resolves both local
  ROMs as ideal; GUI `vitrine` target builds. Full `ctest -j 3` exceeded the 10-minute tool timeout and a direct
  full-suite run was still working through slow unrelated core tests when it was stopped by its PID, so the full
  suite is not reported complete here; all tags touching the changes passed. Left as uncommitted changes in the
  worktree.
