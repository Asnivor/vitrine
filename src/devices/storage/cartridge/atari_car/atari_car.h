// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: atari800 @ c85992c782 src/cartridge.c (the CAR type numbers), GPL-2.0-or-later,
//   Copyright (C) 2001-2010 Piotr Fusik, Copyright (C) 2001-2023 Atari800 development team

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::devices {

// An Atari 8-bit cartridge's .car: "CART", the kind of board and the ROM's sum, big-endian, then the ROM.
struct CarType {
  int number;
  int kb;
  const char* name;
};
// Null for a number that isn't in the table.
[[nodiscard]] const CarType* car_type(int number);

struct CarFile {
  int type = 0;
  std::uint32_t sum = 0;             // of the ROM's bytes
  std::span<const std::uint8_t> rom; // in the image it was read from
};
[[nodiscard]] bool is_car(std::span<const std::uint8_t> image);
// `image` must be one.
[[nodiscard]] CarFile read_car(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
