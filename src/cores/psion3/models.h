// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/psion3/keyboard.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::psion3 {

// What a machine is built on.
enum class Board : std::uint8_t {
  Laptop,     // the MC: an 8086 and the first two chips, with a touchpad
  Handheld,   // the HC: a V30 and the first two chips
  FirstThree, // the Series 3: the same, with a tone dialler
  Three,      // the Series 3a and on: ASIC9 with digital sound
  Siena,      // ASIC9, its disks in a box of their own
  Workabout,  // ASIC9
  WorkaboutMx // the faster one, with a serial memory
};

struct Model {
  std::string_view id; // the setting's value
  std::string_view label;
  std::string_view short_name;
  Board board;
  KeyboardKind keyboard;
  std::string_view default_rom;
  std::size_t ram;
  int clock_hz;
  int width;
  int height;
  int drives;
  const char* keyboard_style;   // the on-screen keyboard's
  const char* fitted = nullptr; // firmware on a disk that came with it
  int fitted_drive = 0;

  [[nodiscard]] bool one_chip() const { return board >= Board::Three; }
  [[nodiscard]] bool two_panels() const { return board == Board::Laptop && height == 400; }
};

struct Chip {
  const char* firmware;
  const char* sha1;
  std::size_t size;
  int times = 1; // in a row in the memory
};

struct Rom {
  std::string_view models;  // separated by commas
  std::string_view version; // the setting's value
  const char* label;
  std::vector<Chip> chips;
  bool interleaved = false; // two chips, one with the words' low bytes

  [[nodiscard]] bool made_for(std::string_view model) const;
};

[[nodiscard]] std::span<const Model> models();
[[nodiscard]] const Model& find_model(std::string_view id); // throws std::runtime_error
[[nodiscard]] std::span<const Rom> roms();
// The disks that came with some machines.
[[nodiscard]] std::span<const Chip> fitted_disks();
// That version for the model, or the model's usual one if it was never made for it.
[[nodiscard]] const Rom& find_rom(const Model& model, std::string_view version);

} // namespace vitrine::cores::psion3
