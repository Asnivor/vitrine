// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/sm510/sm510.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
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
  bool pulls_low = false;      // a pin's button, which connects it to ground and not to the supply
  std::string_view label = {}; // what the game calls it, where the control has a name that many share
};

// How a cartridge of the R-Zone uses the four lines to its console: the buttons' shift register, the loudspeaker and
// the lamp.
enum class Socket : std::uint8_t {
  None,     // a game of its own
  Simple,   // R1 the loudspeaker, R2 the register's load, S1 the lamp, S2 the register's clock
  TwoSounds // S1 the register's load, S2 its clock, S3 and R the loudspeaker, S4 the lamp
};

struct Game {
  std::string_view id = {}; // the model's value
  std::string_view name = {};
  int year = 0;
  devices::Sm510Model chip = devices::Sm510Model::Sm510;
  File program{};
  File melody{};
  std::vector<Pane> panes{}; // several of them: the upper or left one first
  bool side_by_side = false;
  int speaker = 0;          // the output R that it hangs on
  bool always_read = false; // the last line of its buttons has no strobe
  std::vector<Key> keys{};
  std::string_view maker = {};  // where the core has several
  bool direct_sound = false;    // an SM510's outputs R as the program sets them, not cut by its divider
  bool two_sounds = false;      // the buzzer hangs on the output S1 as well, and the buttons' lines begin with S2
  bool pins_low = false;        // BA and B without a button are low
  bool lamp = false;            // R2 lights the display from behind
  Socket socket = Socket::None; // its `keys` are then in the register's order
};

// MAME's name for a game, which its artwork has too: that of its drawing, "gnw_dkong_top.svg", without the pane.
[[nodiscard]] inline std::string artwork_name(const Game& game) {
  std::string_view name = game.panes.front().drawing.label;
  name = name.substr(0, name.rfind('.'));
  for (const std::string_view pane : {"_top", "_bottom", "_left", "_right", "_middle"}) {
    if (name.ends_with(pane)) {
      name.remove_suffix(pane.size());
    }
  }
  return std::string(name);
}

// Nintendo's Game & Watch, in the order of their release within each series.
[[nodiscard]] std::span<const Game> nintendo_games();

// Other makers' games: Konami, Tiger Electronics, Elektronika, Tronica and VTech, each maker's in the order of release.
[[nodiscard]] std::span<const Game> other_games();

// The cartridges of Tiger's R-Zone, in the order of release.
[[nodiscard]] std::span<const Game> rzone_games();

} // namespace vitrine::cores::lcdgames
