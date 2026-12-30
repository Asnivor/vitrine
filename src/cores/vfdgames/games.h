// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::vfdgames {

// Hitachi's HMCS43, HMCS44A and HMCS45A, NEC's uCOM-43 and uCOM-44, and Mitsubishi's MELPS 4.
enum class Chip { Hd38750, Hd38800, Hd38820, D553, D552, M58846 };

// A file as it is known: its name in the sets that go round, its size and its SHA-1.
struct File {
  std::string_view label;
  std::string_view sha1;
  std::size_t size = 0;
};

// The processor's pins are written as in the drawings of the games: "D7", or "C3" for the third bit of NEC's port C, or
// "R13" for the third bit of Hitachi's port R1. "R00-R33" is a run of them, over the ports between; a "." in a list
// stands for a place that no pin has; "INT0", "INT1" and "INT" are the pins that interrupt, and "RESET"
// starts the program anew.

constexpr int kDirect = -1; // a contact to the supply, and not to a line that the program sets

// A button joins one of the game's strobes, or the supply, to a pin.
struct Key {
  std::string_view control;
  int line = kDirect;
  std::string_view pins{};
  std::string_view label{}; // what the case calls it, where the control has a name that many share
};

// A slide switch. Its button moves it on by one position, and from the last to the first.
struct Switch {
  struct Position {
    std::string_view label;
    int line = kDirect;
    std::string_view pins{};  // "" for a position without a contact
    std::uint32_t plates = 0; // of the display, that it connects itself
    int cycles = 0;           // of the machine's clock to an instruction, for a switch on the oscillator; 0: no change
  };
  std::string_view control;
  std::string_view name;
  std::vector<Position> positions{};
};

struct Game {
  std::string_view id{}; // the model's value
  std::string_view name{};
  std::string_view maker{};
  int year = 0;
  Chip chip = Chip::Hd38800;
  int clock_hz = 400'000; // of the oscillator
  int cycles = 4;         // of that, to a machine cycle
  File program{};
  File second_program{}; // another version that was sold
  File drawing{};        // of the display's segments, with titles "grid.plate"
  int width = 0;         // its proportions
  int height = 0;
  std::string_view grids{};      // the pins of the display's grids, from grid 0
  std::string_view plates{};     // and of its plates
  std::string_view plates_too{}; // pins that are joined to the plate of the same number
  std::string_view strobes{};    // the lines that the keys hang on
  std::string_view speaker{};    // the pins it hangs on; with a "~" at its other lead
  std::vector<Key> keys{};
  std::vector<Switch> switches{};
  bool pulled_low = false;   // the keys' pins are high until one is pressed
  std::string_view centre{}; // a pin that a pad in the middle of the stick is on
  int boost = 1;             // for a display whose dimmest parts are on for a shorter time than others'
  std::string_view fading{}; // the pin whose sound fades out after it goes low
  File sound_program{};      // of a second processor that plays the tunes: Pair Match's (pair_match.h), or a COP411
  int cop_clock_hz = 0;      // of that one
  bool cop_loudness = false; // which sets the loudness as well
};

[[nodiscard]] std::span<const Game> hmcs40_games();
[[nodiscard]] std::span<const Game> ucom4_games();
[[nodiscard]] std::span<const Game> melps4_games();

} // namespace vitrine::cores::vfdgames
