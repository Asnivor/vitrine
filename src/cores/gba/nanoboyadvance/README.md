<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NanoBoyAdvance

The emulation of the Game Boy Advance's processor, memory, picture, sound, timers and cartridges, by fleroviux
([nba-emu/NanoBoyAdvance](https://github.com/nba-emu/NanoBoyAdvance)), from commit `55b5cf0ae3d929582ac5bfd486558173502b8354`, `src/nba/`.
GPL-3.0-or-later (`LICENSE` here). It keeps its own style, and is built at the compiler's default warning level.

What Vitrine changed, so that the core neither allocates memory nor uses files, threads or floating point while it runs, and a state holds everything:

- Left out: the configuration, the video, audio and input devices, the replacement of Nintendo's sound mixer, the save files and the save states of its own,
  logging. A fault that was logged and ended the program is a `std::logic_error`.
- `Core` is one class without virtual functions. `Step` runs one instruction, or a wait up to a limit.
- The drawing passes over the cycles in which nothing happens, and draws the text backgrounds one after the other for as many cycles as nothing changes (`DrawTextBackgrounds()`). The result is the same, checked with 200 games and test programs.
- `serialization.cc` is ours: every part goes through Vitrine's archive.
- Saves are plain memory. Flash writes clear bits and don't set them.
- The clock on a cartridge is our own S-3511 (`devices/rtc/s3511`), behind the pins of `rtc.cc`. It has its interrupt as well.
- Ours: the gyroscope with the motor (`gyro_sensor.hh`), the two axes of the tilt sensor (`tilt_sensor.hh`).
- The picture goes out as the console's own 15 bits a dot. The sound is mixed in whole numbers and goes out as steps at the clock where they happen.
- When the start-up is skipped, the processor and the registers are as Nintendo's BIOS leaves them: interrupts allowed, r14 at the cartridge, its last word
  on the bus, the port not in use for the cable.
- For Visual C++: ranges of `case` written out, bit fields of one type.
- Every member has a value from the start, so that nothing of what was in the computer's memory gets into a state.
