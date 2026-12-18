# Coleco Adam core: progress log

A line at every checkpoint: what was done, the command and its result, what is next.

- 2026-12-18 start: read `BRIEF-round3-common.md`, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, the
  MSX/SC-3000/MTX/SVI cores and the shared Z80, TMS9918, SN76489, MC6801, WD1793, floppy and synth devices, plus
  the MAME references (`adam.cpp/.h`, `adamnet/*`, `adam_cas.cpp`, `adam_dsk.cpp`). Measured the local firmware
  SHA-1s (`sha1sum`: OS7 `45bedc4c...`, master `0426e6ea...`, keyboard `83162ffc...`, DDP `b970f11e...`, FDC
  `1cb68891...`, printer `32b40679...`, plus the optional wp_r80/ALF/EOS and FDC alternates). Next: the MC6801
  hooks, the ADAMnet folder and the core skeleton.
- 2026-12-18 skeleton and build: added `src/devices/bus/adamnet/{adamnet,ddp_image}.*`, `src/cores/adam/{adam,
  disk,firmware,keyboard}.*`, the `vitrine_adamnet`/`vitrine_adam` CMake targets, registry entry, tests entry,
  `.osk.adam`, the `adam` key size, TV bezel, licence and notice row. Extended `m6801.h` backwards-compatibly with
  OS3/IS3, the IRQ2 mask check, interrupt-entry cycle accounting, deferred serial RX samples and timestamped TX
  events. `scripts/build.ps1 -NoTest -Target vitrine_cli/vitrine_tests` builds (exit 0).
- 2026-12-18 first boots: SmartWRITER initially drew no picture because the master 6801's IS3 DMA latch was
  overwritten by the port 3 write data; deferring the latch to the end of the instruction fixed it, and the
  keyboard 6801's IRQ2 interrupt storm was fixed by honouring the I mask. The serial bytes were still garbled
  until the timeline was made cycle-exact (TX rings, pending RX sample queue, minimum-executed-time scheduler,
  interrupt-entry cycles). The DDP firmware's motion sense needed `motor && !brake`; after that SmartBASIC from
  `SmartBASIC v1.0 (1983)(Coleco).ddp` reached its banner and prompt (about 4500 frames in the debug build) and
  `PRINT 6*7` printed `42`. Keyboard SHIFT/CONTROL/LOCK were initially blamed, then found to be the test script
  pressing modifiers for one frame only; holding the key across frames gives uppercase and `*` correctly.
- 2026-12-18 disk, cartridges, services: WD2793/flux images boot `SmartBasic v1.0 (1983)(Coleco - LMI).dsk` to
  the prompt (about 660 frames); `SAVE ZZZ` issues real write-sector commands and `written_media()` returns a
  160K `.dsk` containing the new name. Donkey Kong reaches its splash/title screen, keypad 1 selects the option
  and starts the game, and its music writes the SN76489A and makes audio. Super Subroc `.dsk` boots to its skill
  screen. Added `SoundChipLog`, all services, and the 600-frame audio test (480618 stereo frames at 48 kHz =
  10.013 s).
- 2026-12-18 tests and fixes: wrote `[adam]` tests (firmware, SmartWRITER, typing/shift, controllers/OSK,
  SmartBASIC DDP, cartridge with sound, disk game, disk SAVE write-back, sound/log, determinism/savestate),
  `[adamnet]` DDP waveform tests and `[m6801]` tests for IS3/OS3/serial. Fixed the M6801 RX queue savestate
  normalisation (it mutated the ring head on save; now the ring is reconstructed at its saved head). All `[adam]`
  tests pass; `[m6801],[adamnet]`, `[osk],[firmware],[m6801]`, `[allcores]` pass.
- 2026-12-18 docs and final checks: wrote `docs/adam.md`, this log, the ADAMnet README, `docs/firmware.md` Adam
  table, docs index rows and decision 40; final build/test commands and results are recorded below.
- 2026-12-18 final checks: built `vitrine_cli`, `vitrine_tests` and `vitrine` (GUI) with
  `scripts/build.ps1 -NoTest -Target ...` (exit 0). `vitrine_tests.exe "[adam]"` = 10 tests, 1353 assertions, all
  pass (3 m 22 s); `"[m6801],[adamnet]"` = 7 tests, 525 assertions, pass; `"[osk],[firmware],[m6801]"` = 9 tests,
  5098 assertions, pass; `"[allcores]"` = 2397 assertions, pass; `"[mc10]"` = 25 tests, 3446 assertions, pass;
  `"*SmartBASIC from a DDP*"` passes in 1 m 34 s. CLI 600-frame WAV = 480618 stereo frames at 48 kHz (10.013 s);
  Donkey Kong gameplay WAV peaks 1000-9000 after the keypad starts the game; screenshots checked for SmartWRITER,
  SmartBASIC DDP (`42`) and disk (`SAVE ZZZ`), Super Subroc skill screen, Donkey Kong splash/option/gameplay.
  Work is ready for review; open items are in `docs/adam.md` §10.
