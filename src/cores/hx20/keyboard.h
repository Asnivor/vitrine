// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/epson/hx20.cpp (the matrix and each country's legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::hx20 {

// A country's keys: three of the machine's four DIP switches tell the ROM which it has. The machines for mainland Europe
// have another ROM, another set of countries and a key more.
struct Country {
  const char* id;
  const char* label;
  bool european;
  std::uint8_t switches;
};
[[nodiscard]] std::span<const Country> countries();
// Throws std::runtime_error when that ROM doesn't know the country.
[[nodiscard]] const Country& find_country(std::string_view id, bool european);

// The keys, the printer's switch and the DIP switches: eight lines of ten.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, const Country& country, bool disk_drive);

  void sample(const emu::InputFrame& input);
  void power_on();

  // The levels read back on KRTN0 to 9 with some of the lines pulled low: a clear bit in `strobes` for each.
  [[nodiscard]] std::uint16_t read(std::uint8_t strobes) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  MatrixKeyboard keys_;
  std::size_t printer_key_;
  std::uint8_t switches_; // the four DIP switches, set for on
  bool printer_held_ = false;
  bool printer_on_ = true;
};

} // namespace vitrine::cores::hx20
