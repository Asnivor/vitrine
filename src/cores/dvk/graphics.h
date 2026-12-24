// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::dvk {

// The КГД, the graphics card that lays 400 by 286 dots over the terminal's picture. Its 16K are reached a byte at a
// time: +0 what shows (bit 15 the graphics, bit 14 not the text), +2 the byte, +4 its address, +6 the beam's place.
//
// Written from dvk-fpga's description of it (AGPL-3.0, read for facts).
class Graphics {
public:
  static constexpr int kWidth = 400;
  static constexpr int kHeight = 286;

  void power_on();
  void reset();

  [[nodiscard]] std::uint16_t read(int offset, std::uint16_t beam) const;
  void write_low(int offset, std::uint8_t value);
  void write_high(int offset, std::uint8_t value);

  [[nodiscard]] bool shown() const { return shown_; }
  [[nodiscard]] bool hides_text() const { return hides_text_; }
  // Adds the dots, each two wide, to a picture of bytes.
  void draw(std::span<std::uint8_t> dots, int pitch) const;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kMemory = 0x4000;

  std::array<std::uint8_t, kMemory> memory_{};
  std::uint16_t address_ = 0;
  bool shown_ = false;
  bool hides_text_ = false;
};

} // namespace vitrine::cores::dvk
