// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/asic.sv, Copyright (c) 2026 krikzz

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::megadrive {

// The Mega-CD's graphics processor: for each dot of a picture it takes one from a map of stamps, along a line that may
// lie at any angle and scale, and writes the picture as the video chip's characters. All of it is in the word RAM.
//
// It makes one access in three clocks: four for a line's start, two for each dot, one for each four dots written.
class Rotation {
public:
  static constexpr int kStepClocks = 3;
  static constexpr std::size_t kWords = 0x20000;

  explicit Rotation(std::span<std::uint16_t, kWords> memory) : memory_(memory) {}

  void reset();
  // FF8058h to FF8067h, by words. The last one's write starts it.
  [[nodiscard]] std::uint16_t read(int reg) const;
  void write(int reg, std::uint16_t value);

  [[nodiscard]] bool active() const { return state_ != kIdle; }
  // The next access: `priority` is how dots are written (0 always, 1 on empty ones, 2 only full ones). True if the
  // picture is done with it.
  bool step(int priority);
  // Which half of the memory it is at, by the words' numbers; -1 for neither.
  [[nodiscard]] int half() const;

  void sync_state(emu::StateArchive& archive);

private:
  enum State : std::uint8_t { kIdle, kLine, kX, kY, kDeltaX, kDeltaY, kMap, kDot, kWrite };

  [[nodiscard]] std::uint32_t map_address() const;
  [[nodiscard]] int dot() const;
  [[nodiscard]] std::uint32_t dot_address(int& nibble) const;

  std::span<std::uint16_t, kWords> memory_;
  std::array<std::uint16_t, 8> registers_{};
  std::uint32_t vector_ = 0; // a word's number
  State state_ = kIdle;
  std::uint32_t x_ = 0; // 13 bits, and 11 behind the point
  std::uint32_t y_ = 0;
  std::uint16_t delta_x_ = 0;
  std::uint16_t delta_y_ = 0;
  std::uint32_t target_ = 0; // a dot's number
  int left_ = 0;             // dots of the line
  int line_ = 0;
  std::uint16_t stamp_ = 0;
  std::uint16_t made_ = 0; // the four dots
};

// Four dots into a word, with the priority as above; `mask` has the dots that are written.
[[nodiscard]] std::uint16_t put_dots(std::uint16_t old, std::uint16_t dots, std::uint16_t mask, int priority);

} // namespace vitrine::cores::megadrive
