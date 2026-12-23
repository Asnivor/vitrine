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

// The first Pasopia's picture: 16K of nine-bit words, reached through an 8255. A text cell is a character, reversed by
// the ninth bit, or a colour for those after it; the graphics modes read a line of 2K words for each raster.
class Video {
public:
  static constexpr std::size_t kWords = 0x4000;
  static constexpr std::size_t kFontSize = 0x800;

  explicit Video(Display& display) : display_(display) {}
  void set_font(std::span<const std::uint8_t> font);

  void power_on();
  void reset();

  // ---- the first 8255: the address's low half, the data written and the data read ----
  void write_address(std::uint8_t value);
  void write_data(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_data() const { return static_cast<std::uint8_t>(word()); }
  // ---- and the second: the mode, the status, and the address's high half with the ninth bit ----
  void write_mode(std::uint8_t value);
  void write_control(std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;

  // Painted whether or not it is shown: the text's colour comes from the cells that the beam has passed.
  void run_until(int tick, bool render) {
    display_.run_until(tick, render, [this](const Display::Character& character, std::span<std::uint32_t> periods) {
      paint(character, periods);
    });
  }

  [[nodiscard]] std::uint8_t peek(std::size_t address) const { return static_cast<std::uint8_t>(vram_[address]); }
  void poke(std::size_t address, std::uint8_t value) {
    vram_[address] = static_cast<std::uint16_t>((vram_[address] & 0x100) | value);
  }
  void sync_state(emu::StateArchive& archive);

private:
  void paint(const Display::Character& character, std::span<std::uint32_t> periods);
  [[nodiscard]] std::uint16_t word() const {
    return vram_[static_cast<std::size_t>(((control_ & 0x3F) << 8) | address_)];
  }
  void store();

  Display& display_;
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint16_t, kWords> vram_{};
  std::uint8_t address_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t text_colour_ = 7; // set by the last colour code that the beam met
};

} // namespace vitrine::cores::pasopia
