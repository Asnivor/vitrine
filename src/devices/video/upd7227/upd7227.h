// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/video/upd7227.cpp and upd7227.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// NEC's uPD7227, which drives a dot-matrix LCD of forty columns by sixteen rows from its own memory: two banks of forty
// bytes, a byte to a column of eight dots with the top one in bit 0. It is written over a serial line, a bit at a clock
// with bit 0 first, and a panel takes several with their data lines in common and a select each.
//
// Not modelled: the time a command takes (the busy level on the serial output) and the blinking memory.
class Upd7227 {
public:
  static constexpr int kColumns = 40;
  static constexpr int kRows = 16;

  void reset();

  void set_selected(bool selected);
  // True: the bits that follow are commands, not data.
  void set_command(bool command);
  // One pulse of the serial clock, with the level of the data line.
  void clock(bool data);
  // The serial output: a bit being read, or high when the chip is ready.
  [[nodiscard]] bool output() const { return output_; }

  [[nodiscard]] bool lit(int column, int row) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBankSize = 0x40;

  void receive(std::uint8_t value);
  void execute(std::uint8_t command);
  void store(std::uint8_t value);
  [[nodiscard]] std::uint8_t& at_pointer() { return memory_[pointer_]; }

  std::array<std::uint8_t, 2 * kBankSize> memory_{};
  bool selected_ = false;
  bool command_ = true;
  bool output_ = true;
  bool display_on_ = false;
  std::uint8_t shift_ = 0;
  std::uint8_t bits_ = 0;
  std::uint8_t pointer_ = 0;
  std::uint8_t mode_ = 0;
};

} // namespace vitrine::devices
