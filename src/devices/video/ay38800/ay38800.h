// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:David Viens
// Derived from: MAME @ db241df3f0 src/mame/unisonic/gic.cpp (the screen's layout, the clocks and the sound)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// General Instrument's AY-3-8800-1, the Graphics Interface Chip: a picture of characters and playing cards, and a tone,
// from 256 bytes that it shares with the processor. See README.md.
class Ay38800 {
public:
  static constexpr std::size_t kRamSize = 256;
  static constexpr std::size_t kCharactersSize = 512;

  // The chip's clock is the television's colour, 3.579545 MHz, which is a dot.
  static constexpr int kLineClocks = 228;
  static constexpr int kLines = 262;
  static constexpr int kFrameClocks = kLineClocks * kLines;
  // The processor has the RAM while the picture's 194 lines aren't being read.
  static constexpr int kProcessorClocks = kLineClocks * 68;
  // How often the sound may change.
  static constexpr int kSoundClocks = 2 * kLineClocks;

  static constexpr int kWidth = 190;
  static constexpr int kHeight = 224;

  explicit Ay38800(std::span<const std::uint8_t, kCharactersSize> characters) : characters_(characters) {}

  // The picture from the RAM as it is while the chip reads it.
  void draw(std::span<const std::uint8_t, kRamSize> ram);
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  // The processor's turn begins: the sound's counter starts again, which is what makes it buzz.
  void begin_field() {
    count_ = 0;
    high_ = false;
  }
  // Every kSoundClocks: the sound's level from here on.
  bool step_sound(std::span<const std::uint8_t, kRamSize> ram);

  void sync_state(emu::StateArchive& archive);

private:
  void put(int x, int y, std::uint32_t colour);
  void draw_cell(int x, int y, int code, std::uint32_t paper);

  std::span<const std::uint8_t, kCharactersSize> characters_;
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
  int count_ = 0;
  bool high_ = false;
};

} // namespace vitrine::devices
