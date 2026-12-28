<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The MIDI sound module

A Roland MT-32 or CM-32L on a machine's MIDI OUT, played by Munt (`libmt32emu`, a vcpkg port). Added on 28 December 2026.

- **Machines:** every core with an `emu::MidiOut` service: the Atari ST, TT and Falcon, the PCs (MPU-401), the PC-98 (MPU-PC98), the X68000 (CZ-6BM1), the FS-A1GT
  and the SAM Coupé. A new one calls `emu::add_midi_module_settings()` in its settings and `emu::with_midi_module_firmware()` on its firmware
  list (`src/emu/midi_module.h`), and needs nothing else.
- **Settings**, on the core's own page: `midi_module` (None, MT32, CM32L; the MT-32 by default) and `midi_volume`. They are cosmetic: the
  module isn't part of the machine, so it is in neither states nor movies.
- **ROMs** (local only, all optional): `midi.mt32_control`, `midi.mt32_pcm`, `midi.cm32l_control`, `midi.cm32l_pcm`. In MAME's sets the MT-32's
  program is two halves to interleave (`mt32_1.0.7.ic27`, `ic26`), and `cm32l_pcm.rom` is not the one Munt knows: join
  `r15449121.ic9` and `r15179945.ic8`.
- **How:** `host::Session` makes the module (`src/host/midi/roland_module.h`) at the first MIDI byte, gives it each frame's bytes with their
  times and mixes its 48 kHz analogue output over the machine's sound: `Session::audio()`, which the GUI, the dumps and the CLI's
  `--dump` use. The digest is the machine's alone. The module's sound is a frame late, so that notes keep their spacing.
- **Repeatable:** the same movie gives the same sound. Munt varies its pitch timer with `rand()`, which the module seeds for each frame.
- **States and rewind:** loading a state ends every note but leaves the module as it was set up, as with a real one.
- **Its display:** what a program writes there ("SIERRA Presents ....") is shown as a message.

Checked with *King's Quest IV* on the ST and *Space Quest III* on a 286 with an MPU-401 (`soundDrv = MT32.DRV` in `RESOURCE.CFG`).

Not done: MIDI in, General MIDI (a Sound Canvas), and choosing one of the CM-32L's rarer program ROMs.
