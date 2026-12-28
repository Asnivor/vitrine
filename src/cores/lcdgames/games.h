// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/sm510/sm510.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::lcdgames {

// A file as it is known: its name in the sets that go round, its size and its SHA-1. Without a name there is none.
struct File {
  std::string_view label;
  std::string_view sha1;
  std::size_t size = 0;
  std::string_view older_sha1; // of an earlier dump, which does as well or nearly
};

// A pane of the display: the drawing of its segments, and its proportions.
struct Pane {
  File drawing;
  int width = 0;
  int height = 0;
};

// A button between a line of buttons, or one of the pins BA and B, and the inputs K that it raises.
struct Key {
  static constexpr int kBa = 8;
  static constexpr int kB = 9;
  std::string_view control;
  int line = 0;
  int bits = 0;
  bool pulls_low = false; // a pin's button, which connects it to ground and not to the supply
};

struct Game {
  std::string_view id; // the model's value
  std::string_view name;
  int year = 0;
  devices::Sm510Model chip = devices::Sm510Model::Sm510;
  File program;
  File melody;
  std::vector<Pane> panes; // two of them: the upper or left one first
  bool side_by_side = false;
  int speaker = 0;          // the output R that it hangs on
  bool always_read = false; // its one line of buttons has no strobe
  std::vector<Key> keys;
};

// Nintendo's Game & Watch, in the order of their release within each series.
[[nodiscard]] std::span<const Game> nintendo_games();

} // namespace vitrine::cores::lcdgames
