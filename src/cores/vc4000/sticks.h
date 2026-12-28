// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, Robbbert, Manfred Schneider (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/interton/vc4000_v.cpp (the sticks' values)
// Modifications: Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>

namespace vitrine::cores::vc4000 {

inline constexpr std::size_t kPlayers = 2;

// A stick: two potentiometers, of which the PVI makes a number each. On some of the consoles a spring brings it back,
// on others it stays where it was left, and a few games count on the one or the other.
class Stick {
public:
  // What the chip makes of it at its ends and let go.
  struct Range {
    std::int32_t least = 20;
    std::int32_t middle = 105;
    std::int32_t most = 225;
  };

  Stick(emu::ControllerDefinition& controller, const std::string& player, Range range)
      : range_(range), up_(controller.add_button(player + " Up", player)),
        down_(controller.add_button(player + " Down", player)), left_(controller.add_button(player + " Left", player)),
        right_(controller.add_button(player + " Right", player)),
        axes_{controller.add_axis(player + " Horizontal", {range.least, range.most, range.middle}, player),
              controller.add_axis(player + " Vertical", {range.least, range.most, range.middle}, player)},
        at_{range.middle, range.middle}, axes_at_{range.middle, range.middle} {}
  Stick(emu::ControllerDefinition& controller, const std::string& player) : Stick(controller, player, Range{}) {}

  void sample(const emu::InputFrame& input, bool stays) {
    move(0, input.axis(axes_[0]), input.pressed(left_), input.pressed(right_), stays);
    move(1, input.axis(axes_[1]), input.pressed(up_), input.pressed(down_), stays);
  }
  [[nodiscard]] std::uint8_t value(std::size_t way) const { return static_cast<std::uint8_t>(at_[way]); }

  void sync_state(emu::StateArchive& archive, const std::string& name) {
    archive.sync_array(name + "_at", std::span(at_));
    archive.sync_array(name + "_axes_at", std::span(axes_at_));
  }

private:
  void move(std::size_t way, std::int32_t axis, bool less, bool more, bool stays) {
    constexpr std::int32_t kStep = 5;
    if (!stays) {
      at_[way] = less == more ? axis : less ? range_.least : range_.most;
    } else {
      if (axis != axes_at_[way]) {
        at_[way] = axis;
      }
      at_[way] += less == more ? 0 : less ? -kStep : kStep;
    }
    axes_at_[way] = axis;
    at_[way] = std::clamp(at_[way], range_.least, range_.most);
  }

  Range range_;
  std::size_t up_;
  std::size_t down_;
  std::size_t left_;
  std::size_t right_;
  std::array<std::size_t, 2> axes_;
  std::array<std::int32_t, 2> at_;
  std::array<std::int32_t, 2> axes_at_;
};

// The first player's are the arrow keys, the second's I, J, K and L.
inline std::map<std::string, std::string> stick_bindings() {
  std::map<std::string, std::string> bindings;
  constexpr std::array<std::pair<const char*, const char*>, 4> kWays = {
      {{"Up", "I"}, {"Down", "K"}, {"Left", "J"}, {"Right", "L"}}};
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string number = std::to_string(player + 1);
    for (const auto& [way, second_key] : kWays) {
      const std::string name = way;
      std::string control = "P" + number + " " + name;
      bindings[std::move(control)] = (player == 0 ? name : std::string(second_key)) + ", Pad" + number + " " + name +
                                     ", Pad" + number + " LStick" + name;
    }
  }
  return bindings;
}

} // namespace vitrine::cores::vc4000
