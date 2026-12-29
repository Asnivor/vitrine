// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari5200/controls.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::atari5200 {
namespace {

using vc4000::Stick;

constexpr Stick::Range kStick = {4, 114, 224}; // POKEY's counts at a stick's ends, about
constexpr int kMostRoll = 127;                 // the ball's counts in a frame
constexpr int kRollScale = 3;                  // POKEY's for each

struct Cap {
  const char* name;
  int code;
  const char* first;  // the first player's keys, and their gamepad's button
  const char* others; // the other gamepads' button
};
constexpr std::array<std::array<Cap, 3>, 5> kCaps = {{
    {{{"Start", 12, "Return, Pad1 Start", "Start"},
      {"Pause", 8, "P, Pad1 Back", "Back"},
      {"Reset", 4, "Backspace, Pad1 LT", "LT"}}},
    {{{"1", 15, "1, Keypad 1", ""}, {"2", 14, "2, Keypad 2", ""}, {"3", 13, "3, Keypad 3", ""}}},
    {{{"4", 11, "4, Keypad 4", ""}, {"5", 10, "5, Keypad 5", ""}, {"6", 9, "6, Keypad 6", ""}}},
    {{{"7", 7, "7, Keypad 7", ""}, {"8", 6, "8, Keypad 8", ""}, {"9", 5, "9, Keypad 9", ""}}},
    {{{"*", 3, "-, Keypad *, Pad1 LB", "LB"}, {"0", 2, "0, Keypad 0", ""}, {"#", 1, "=, Keypad Enter, Pad1 RB", "RB"}}},
}};

[[nodiscard]] std::string player_name(std::size_t player) { return "P" + std::to_string(player + 1); }

// The names have to outlive the table.
struct Name {
  std::string control;
  std::string host;
};
const std::vector<Name>& names() {
  static const std::vector<Name> kNames = [] {
    std::vector<Name> list;
    for (std::size_t player = 0; player < Controls::kMost; ++player) {
      for (const auto& row : kCaps) {
        for (const Cap& cap : row) {
          const std::string pad = cap.others;
          list.push_back({player_name(player) + " " + cap.name, player == 0 ? cap.first
                                                                : pad.empty()
                                                                    ? ""
                                                                    : "Pad" + std::to_string(player + 1) + " " + pad});
        }
      }
    }
    return list;
  }();
  return kNames;
}

std::vector<MatrixRow> key_rows(std::size_t players) {
  const auto& all = names();
  std::vector<MatrixRow> rows;
  std::size_t index = 0;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (std::size_t player = 0; player < players; ++player) {
      if (player != 0) {
        row.keys.emplace_back();
      }
      for (std::size_t column = 0; column < caps.size(); ++column) {
        const Name& name = all[player * kCaps.size() * caps.size() + index + column];
        MatrixKey key;
        key.control = name.control.c_str();
        key.label = caps[column].name;
        key.host = name.host.c_str();
        key.line = static_cast<int>(player);
        key.bit = caps[column].code;
        row.keys.push_back(key);
      }
    }
    index += caps.size();
    rows.push_back(std::move(row));
  }
  return rows;
}

} // namespace

Controls::Controls(emu::ControllerDefinition& controller, std::size_t plugged, bool trak_ball)
    : plugged_(std::min(plugged, kMost)), trak_ball_(trak_ball), keys_(controller, key_rows(plugged_)) {
  for (std::size_t player = 0; player < plugged_; ++player) {
    const std::string name = player_name(player);
    sticks_.emplace_back(controller, name, kStick);
    buttons_.push_back(
        {controller.add_button(name + " Fire", name), controller.add_button(name + " Upper Fire", name)});
  }
  if (trak_ball_) {
    ball_ = {controller.add_axis("P1 Mouse X", {-kMostRoll, kMostRoll, 0}, "Mouse"),
             controller.add_axis("P1 Mouse Y", {-kMostRoll, kMostRoll, 0}, "Mouse")};
  }
}

void Controls::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t player = 0; player < plugged_; ++player) {
    sticks_[player].sample(input, false);
    lower_[player] = input.pressed(buttons_[player].lower);
    upper_[player] = input.pressed(buttons_[player].upper);
    for (std::size_t way = 0; way < 2; ++way) {
      int pot = sticks_[player].value(way);
      if (trak_ball_ && player == 0) {
        pot += input.axis(ball_[way]) * kRollScale;
      }
      pots_[player * 2 + way] = static_cast<std::uint8_t>(std::clamp<int>(pot, kStick.least, kStick.most));
    }
  }
}

std::map<std::string, std::string> Controls::bindings() {
  auto bindings = MatrixKeyboard::bindings(key_rows(kMost));
  bindings.merge(vc4000::stick_bindings()); // two players'
  for (std::size_t player = 0; player < kMost; ++player) {
    const std::string name = player_name(player);
    const std::string pad = "Pad" + std::to_string(player + 1);
    bindings[name + " Fire"] = (player == 0 ? "Space, " : player == 1 ? "N, " : "") + pad + " A";
    bindings[name + " Upper Fire"] = (player == 0 ? "Left Ctrl, " : player == 1 ? "M, " : "") + pad + " B";
    if (player >= vc4000::kPlayers) {
      for (const char* way : {"Up", "Down", "Left", "Right"}) {
        bindings[name + " " + way] = pad + " " + way + ", " + pad + " LStick" + way;
      }
    }
  }
  return bindings;
}

void Controls::sync_state(emu::StateArchive& archive) {
  for (std::size_t player = 0; player < plugged_; ++player) {
    sticks_[player].sync_state(archive, "stick" + std::to_string(player));
  }
}

} // namespace vitrine::cores::atari5200
