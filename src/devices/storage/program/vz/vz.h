// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/vtech1.cpp (the .vz loader)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace vitrine::devices {

// A VTech Laser's or VZ's .vz: a 24-byte heading, then a program that goes straight into memory.
struct VzProgram {
  std::string name; // what the heading says, in the machine's characters
  bool basic = false;
  std::uint16_t start = 0;
  std::span<const std::uint8_t> data; // in the image it was read from
};

[[nodiscard]] bool is_vz(std::span<const std::uint8_t> image);
// Throws std::runtime_error; `name` is the file's, for its message.
[[nodiscard]] VzProgram read_vz(std::span<const std::uint8_t> image, const std::string& name);

} // namespace vitrine::devices
