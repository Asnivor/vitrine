// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/maths.cpp

#pragma once

#include "cores/neo6502/memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vitrine::neo6502 {

// The same results on every computer, unlike the C library's, whose last bits differ.
[[nodiscard]] double sine(double angle);
[[nodiscard]] double cosine(double angle);
[[nodiscard]] double arctangent(double value);
[[nodiscard]] double arctangent2(double y, double x);
[[nodiscard]] double exponential(double value);
[[nodiscard]] double logarithm(double value);
[[nodiscard]] double power(double base, double exponent);
// Towards nothing, and to the nearest number there is for one too large, as the RP2040's library has it.
[[nodiscard]] std::int32_t to_int(double value);

struct NumberText {
  std::array<char, 40> letters{};
  std::size_t length = 0;
  [[nodiscard]] std::string_view view() const { return {letters.data(), length}; }
};
// As the firmware's printf has "%f", which goes to powers of ten past a thousand million.
[[nodiscard]] NumberText print_float(float value);

// Numbers in the 65C02's memory: a byte of its kind (bit 6: a float) and four of its value, `step` apart.
class Maths {
public:
  explicit Maths(Memory& memory) : memory_(memory) {}
  void reset();
  // The error byte, with the numbers written back.
  std::uint8_t call(int function, int parameters);
  void sync_state(emu::StateArchive& s);

private:
  struct Number {
    bool is_float = false;
    std::uint32_t bits = 0;
    [[nodiscard]] float as_float() const;
    [[nodiscard]] std::int32_t as_int() const;
  };
  [[nodiscard]] Number read(int at) const;
  void put(float value);
  void put(std::int32_t value);
  [[nodiscard]] float angle_in(float value) const;
  [[nodiscard]] float angle_out(double value) const;
  [[nodiscard]] std::uint32_t random();
  void add_decimals(int from);
  [[nodiscard]] std::uint8_t from_text(int from);
  void to_text(int to);

  Memory& memory_;
  int first_ = 0; // the first number's address, one before the second's
  int step_ = 0;
  bool degrees_ = true;
  std::uint64_t random_ = 1;
};

} // namespace vitrine::neo6502
