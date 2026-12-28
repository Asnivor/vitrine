// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/pic165x/pic165x.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pic165x {

// What the chip holds on its pins, which are high until it says otherwise.
struct Pins {
  std::uint8_t a = 0xFF;
  std::uint8_t b = 0xFF;
  std::uint8_t c = 0xFF;
  std::uint8_t d = 0xFF;
  bool tone = false; // of the oscillator on the board, in the game that has one
  friend bool operator==(const Pins&, const Pins&) = default;
};

// The buttons and switches that are closed, by line.
using Lines = std::span<const std::uint32_t>;

enum class Port { A, B, C, D };

// What the chip's counter pin, RTCC, is wired to.
enum class Counts { Nothing, Cycles, PortB0, PortC7 };

// Parts around the loudspeaker.
enum class Sound {
  Plain,
  FadingByB6, // a capacitor, filled while the pin is low, that the volume follows
  FadingByC7,
  Gated,      // a tone from the board, which the chip lets through
  Synthesiser // three pins in steps, and a capacitor for the volume that two more fill
};

struct PicGame {
  handhelds::Game game;
  devices::Pic165xModel chip = devices::Pic165xModel::Pic1655;
  const char* label = ""; // on the chip
  const char* sha1 = "";
  Counts counts = Counts::Nothing;
  Sound sound = Sound::Plain;
  Port buttons = Port::A; // where the program finds them
  handhelds::Game::Outputs (*wire)(const Pins& pins) = nullptr;
  // What is closed between the port's pins and ground.
  std::uint32_t (*read)(Port port, const Pins& pins, const Lines& lines) = nullptr;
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

// Port C as both sides of a matrix: its low four pins cross the high ones, and the program holds either side low.
[[nodiscard]] inline std::uint32_t crossed(const Lines& lines, std::uint8_t c, int count) {
  constexpr std::uint32_t kLow = 0x0F;
  const std::uint32_t held = ~std::uint32_t{c};
  std::uint32_t high = 0;
  for (int line = 0; line < count; ++line) {
    if ((lines[static_cast<std::size_t>(line)] & held & kLow) != 0) {
      high |= 0x10u << line;
    }
  }
  return high | (closed_on(lines, held >> 4, count) & kLow);
}

[[nodiscard]] std::span<const PicGame* const> games();
[[nodiscard]] std::vector<const PicGame*> toy_games();
[[nodiscard]] std::vector<const PicGame*> sport_games();

} // namespace vitrine::cores::pic165x
