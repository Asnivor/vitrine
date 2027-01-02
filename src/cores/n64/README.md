<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nintendo 64 motherboard

Its document is [docs/n64.md](../../../docs/n64.md).

* `n64.cpp` connects the board to the host, including the media bay, the two
  settings schemas and field output. `debug.h` exposes
  VR4300 registers, instruction hooks and a partial disassembler.
* `machine.cpp` connects the existing VR4300 to the event deadlines and state archive.
  The cartridge must stay alive while the board uses its ROM.
* `bus.cpp` handles big-endian byte lanes and side-effect-free cache line inspection.
* `rdram.cpp` maps the chain of 2 MiB chips. `interfaces.cpp` handles register writes,
  interrupts, transfers and scanline counters.
* `video.cpp` filters scanlines from RDRAM and weaves interlaced fields.
  `audio.cpp` clocks stereo samples from the two-entry AI DMA queue.
* `pif.cpp` handles Joybus pads, the mouse, Controller Paks, Rumble Paks,
  Bio Sensor, EEPROM and the RTC. The VRU protocol in `vru.h` uses recorded
  word choices. Transfer Paks bridge the four Game Boy cartridge slots to
  `devices::GameBoyCartridge`. PI accesses banked SRAM through
  `bus.cpp`. `interfaces.cpp` schedules FlashRAM programming and erasure.
  The host stores each cartridge's battery by normalised ROM hash.
  `ControllerPakSlot` in `n64.cpp` owns separate 32 KiB `.mpk` images
  and exposes their changes through the media bay. The board borrows
  the selected image while it is in the controller.
* `cartridge.cpp` normalises byte order and uses the ISC ares-derived save IDs
  in `backup.h`. `cic.cpp` contains the ISC ares-derived checksum
  and CIC logic. The rest of the board follows the N64brew register descriptions.

Local framebuffer tests compare the source image before VI filtering in both CPU modes.
