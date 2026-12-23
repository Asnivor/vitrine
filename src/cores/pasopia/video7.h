// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pasopia/display.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::pasopia {

// The Pasopia 7's picture: three planes of 16K, the green one shared with the text, four attribute bits beside each of
// its bytes, and a palette of 16 entries. All of it comes from the circuit diagrams (docs/pasopia.md, section 3).
class Video7 {
public:
  static constexpr std::size_t kPlaneSize = 0x4000;
  static constexpr std::size_t kFontSize = 0x1000;

  // `font` is the character ROM: 256 characters of 8 bytes, then the same reversed.
  explicit Video7(Display& display) : display_(display) {}
  void set_font(std::span<const std::uint8_t> font);

  void power_on();
  void reset();

  // ---- the CPU's window at &8000 ----
  [[nodiscard]] std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int address) const;

  // ---- the ports of the two 8255s ----
  void write_mode(std::uint8_t value);
  void write_planes(std::uint8_t value) { planes_ = value; }
  void write_attribute(std::uint8_t value) { attribute_ = value; }
  void write_control(std::uint8_t value) { control_ = value; }
  [[nodiscard]] std::uint8_t status() const;

  void run_until(int tick, bool render) {
    display_.run_until(tick, render,
                       [this, render](const Display::Character& character, std::span<std::uint32_t> periods) {
                         if (render) {
                           paint(character, periods);
                         }
                       });
  }

  [[nodiscard]] std::span<std::uint8_t> planes() { return vram_; }
  void sync_state(emu::StateArchive& archive);

private:
  void paint(const Display::Character& character, std::span<std::uint32_t> periods) const;
  [[nodiscard]] bool mode(std::uint8_t bit) const { return (mode_ & bit) != 0; }

  Display& display_;
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, 3 * kPlaneSize> vram_{}; // blue, red, green
  std::array<std::uint8_t, kPlaneSize> attributes_{};
  std::array<std::uint8_t, 16> palette_{};
  std::uint8_t mode_ = 0;
  std::uint8_t planes_ = 0;
  std::uint8_t attribute_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t read_attribute_ = 0; // of the last byte read from the green plane
};

} // namespace vitrine::cores::pasopia
