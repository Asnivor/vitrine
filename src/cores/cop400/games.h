// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/cop400/cop400.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::cop400 {

// What the chip holds on its pins; where there are two chips, those of the second.
struct Pins {
  std::uint8_t l = 0; // while the chip doesn't drive them, what the board makes of them
  std::uint8_t d = 0;
  std::uint8_t g = 0;
  bool so = false;
  bool sk = false;
  std::uint8_t first_g = 0;  // of the first of two chips
  std::uint8_t position = 0; // of what moves in the game, if anything does
  friend bool operator==(const Pins&, const Pins&) = default;
};

// What the board puts on the pins that the program reads. Those without a wire are low.
struct Inputs {
  std::uint8_t l = 0;
  std::uint8_t g = 0;
  std::uint8_t in = 0;
  bool si = false;
};

// The buttons and switches that are closed, by line.
using Lines = std::span<const std::uint32_t>;

// What moves, or happens after a while.
enum class Extra {
  None,
  Motor,    // turns while D3 is low, once in six seconds
  Wand,     // lights and contacts on an arm, which the player moves with the buttons of line 1
  PowerOff, // the program switches the supply off with SK
};

struct ProgramFile {
  const char* label = ""; // on the chip
  const char* sha1 = "";
};

struct CopGame {
  handhelds::Game game;
  devices::Cop400Model chip = devices::Cop400Model::Cop420;
  ProgramFile program;
  ProgramFile second; // of the second chip, in the games with two, which share L and talk through SO and SI
  std::uint8_t floating_l = 0;
  Extra extra = Extra::None;
  handhelds::Game::Outputs (*wire)(const Pins& pins) = nullptr;
  Inputs (*read)(const Pins& pins, const Lines& lines) = nullptr;
};

// ---- for the tables ----

[[nodiscard]] inline int loud(bool high) { return high ? handhelds::Game::kSpeakerFull : 0; }

// Of `count` pins that ask for a line of buttons each by going low, the lines from `first` on that are asked for.
[[nodiscard]] inline std::uint32_t low_lines(std::uint32_t pins, int first, int count) {
  return (~pins & ((1u << count) - 1)) << first;
}

// What is closed on those lines.
[[nodiscard]] inline std::uint32_t down(const Lines& lines, std::uint32_t pins, int first, int count) {
  std::uint32_t bits = 0;
  for (int line = 0; line < count; ++line) {
    if ((pins >> line & 1) == 0) {
      bits |= lines[static_cast<std::size_t>(first + line)];
    }
  }
  return bits;
}

[[nodiscard]] std::span<const CopGame* const> games();
[[nodiscard]] std::vector<const CopGame*> toy_games();
[[nodiscard]] std::vector<const CopGame*> sport_games();
[[nodiscard]] std::vector<const CopGame*> desk_games();
[[nodiscard]] std::vector<const CopGame*> later_games();

} // namespace vitrine::cores::cop400
