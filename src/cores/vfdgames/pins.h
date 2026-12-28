// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::vfdgames {

// Who made the processor.
enum class Family { Hitachi, Nec, Mitsubishi };

// The pins that a table names (games.h), as numbers: four to a port, from 0. NEC's ports are A to I; of Hitachi's, R0
// to R7 come first and then D, whose sixteen pins are four of these groups. Mitsubishi's are S (two groups), F, G, U, K
// and T, and D as Hitachi's. The interrupts' pins follow.
constexpr std::size_t kGroups = 12; // of four outputs
constexpr int kPins = 48;
constexpr int kInt0 = 48;
constexpr int kInt1 = 49;
constexpr int kReset = 50;  // starts the program anew
constexpr int kFirstD = 32; // Hitachi's and Mitsubishi's
constexpr int kNoPin = -1;

// The pins of a list. Throws std::runtime_error for what isn't one.
[[nodiscard]] std::vector<int> read_pins(std::string_view list, Family family);
[[nodiscard]] std::uint64_t pin_mask(std::string_view list, Family family);

// What a game makes of its processor's outputs. Each group of four has a table of what its sixteen values do, so that
// a change costs one look and a sum of the groups.
class Wiring {
public:
  struct Lines {
    std::uint32_t grids = 0;
    std::uint64_t plates = 0;
    std::uint32_t strobes = 0;
    int speaker = 0;
  };

  Wiring(std::string_view grids, std::string_view plates, std::string_view strobes, std::string_view speaker,
         Family family, std::string_view plates_too = "");

  void put(std::size_t group, std::uint8_t value) { values_[group] = value & 0xF; }
  [[nodiscard]] Lines lines() const {
    Lines all;
    for (std::size_t group = 0; group < kGroups; ++group) {
      const Lines& part = tables_[group][values_[group]];
      all.grids |= part.grids;
      all.plates |= part.plates;
      all.strobes |= part.strobes;
      all.speaker += part.speaker;
    }
    return all;
  }
  [[nodiscard]] bool high(int pin) const { return (values_[group_of(pin)] >> (pin % 4) & 1) != 0; }

  [[nodiscard]] std::size_t grid_count() const { return grid_count_; }
  // The leads of the loudspeaker that push it one way, or the other if they are more.
  [[nodiscard]] int loudest() const { return loudest_; }

  // For the savestate.
  [[nodiscard]] std::array<std::uint8_t, kGroups>& values() { return values_; }

private:
  [[nodiscard]] static std::size_t group_of(int pin) { return static_cast<std::size_t>(pin) / 4; }
  template <class Add>
  void each_value(int pin, Add&& add) {
    for (std::size_t value = 0; value < 16; ++value) {
      if ((value >> (pin % 4) & 1) != 0) {
        add(tables_[group_of(pin)][value]);
      }
    }
  }

  std::array<std::array<Lines, 16>, kGroups> tables_{};
  std::array<std::uint8_t, kGroups> values_{};
  std::size_t grid_count_ = 0;
  int loudest_ = 1;
};

} // namespace vitrine::cores::vfdgames
