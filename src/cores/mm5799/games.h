// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/mm5799/mm5799.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mm5799 {

// What the chip holds on its pins.
struct Pins {
  std::uint8_t digits = 0; // DO1 to DO4
  std::uint8_t s = 0;      // the segments
  std::uint8_t f = 0;
  bool blank = true;      // BLK
  std::uint16_t walk = 0; // the digits that a DS8874 has chosen, in the games with one
  friend bool operator==(const Pins&, const Pins&) = default;
};

// The buttons and switches that are closed, by line.
using Lines = std::span<const std::uint32_t>;

struct File {
  const char* label = ""; // on the chip
  const char* sha1 = "";
};

struct MmGame {
  handhelds::Game game;
  File program;
  File figures{"mm5799_common1_output.pla", "4f1e1977e96e53d1d716b7785c4c3971ed9ff65b"}; // National's own array
  devices::Mm5799Options options;
  bool walker = false;  // a DS8874 between the digits' pins and the display
  bool do3_low = false; // DO3 is tied low
  int inb_line = -1;    // the line whose button is on INB
  handhelds::Game::Outputs (*wire)(const Pins& pins) = nullptr;
  std::uint32_t (*k)(const Pins& pins, const Lines& lines) = nullptr;
  std::uint32_t (*f)(const Pins& pins, const Lines& lines, std::uint32_t f) = nullptr; // `f` is what the chip holds
};

// ---- for the tables ----

[[nodiscard]] inline int loud(bool high) { return high ? handhelds::Game::kSpeakerFull : 0; }

// What is closed on the lines, from the first on, whose bit in `asked` is set.
[[nodiscard]] inline std::uint32_t closed_on(const Lines& lines, std::uint32_t asked, int count) {
  std::uint32_t bits = 0;
  for (int line = 0; line < count; ++line) {
    if ((asked >> line & 1) != 0) {
      bits |= lines[static_cast<std::size_t>(line)];
    }
  }
  return bits;
}

[[nodiscard]] std::span<const MmGame* const> games();
[[nodiscard]] std::vector<const MmGame*> sport_games();
[[nodiscard]] std::vector<const MmGame*> desk_games();

} // namespace vitrine::cores::mm5799
