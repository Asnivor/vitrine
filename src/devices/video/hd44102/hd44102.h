// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/video/hd44102.cpp and hd44102.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Hitachi's HD44102, which drives fifty columns of a dot-matrix LCD from 200 bytes of its own memory: four pages of eight
// rows, a byte to a column with its top dot in bit 0. A panel takes several, side by side.
//
// Not modelled: the busy flag, up for some microseconds after each access.
class Hd44102 {
public:
  static constexpr int kColumns = 50;
  static constexpr int kRows = 32;

  void reset();

  [[nodiscard]] std::uint8_t read_status() const { return status_; }
  [[nodiscard]] std::uint8_t read_data();
  void write_control(std::uint8_t value);
  void write_data(std::uint8_t value);

  [[nodiscard]] bool lit(int column, int row) const;
  [[nodiscard]] bool display_on() const { return (status_ & kOff) == 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPages = 4;
  static constexpr std::uint8_t kUp = 0x40;  // the address counts up
  static constexpr std::uint8_t kOff = 0x20; // the display is off

  void advance();
  [[nodiscard]] std::uint8_t& at_address() {
    return memory_[static_cast<std::size_t>(page_ * kColumns + column_)];
  }

  std::array<std::uint8_t, kPages * kColumns> memory_{};
  std::uint8_t status_ = kOff | kUp;
  std::uint8_t output_ = 0; // a read gives the byte fetched by the one before
  int first_page_ = 0;      // shown at the top
  int page_ = 0;
  int column_ = 0;
};

} // namespace vitrine::devices
