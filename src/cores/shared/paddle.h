// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::cores {

// A potentiometer that moves something up and down: "P1 Up" and "P1 Down" turn it for as long as they are held, and an
// axis puts it anywhere at once. The axis has the last word only when it moves, so that a mouse lying still doesn't
// stop the buttons. An axis whose name ends in " Y" follows the host's pointer over the picture (App::pointer_axes).
class Paddle {
public:
  static constexpr std::int32_t kMost = 255;

  Paddle(emu::ControllerDefinition& controller, int player, bool pointer)
      : up_(controller.add_button(name(player, "Up"), group(player))),
        down_(controller.add_button(name(player, "Down"), group(player))),
        axis_(controller.add_axis(name(player, pointer ? "Paddle Y" : "Paddle"), {0, kMost, kMiddle}, group(player))) {}

  // With names of its own, for a machine whose dials have others.
  struct Names {
    std::string up;
    std::string down;
    std::string axis;
    std::string group;
  };
  Paddle(emu::ControllerDefinition& controller, const Names& names)
      : up_(controller.add_button(names.up, names.group)), down_(controller.add_button(names.down, names.group)),
        axis_(controller.add_axis(names.axis, {0, kMost, kMiddle}, names.group)) {}

  void sample(const emu::InputFrame& input) {
    const std::int32_t axis = input.axis(axis_);
    if (axis != axis_at_) {
      axis_at_ = axis;
      position_ = axis;
    }
    position_ += input.pressed(down_) ? kTurnPerFrame : 0;
    position_ -= input.pressed(up_) ? kTurnPerFrame : 0;
    position_ = std::clamp(position_, std::int32_t{0}, kMost);
  }

  // 0 is the top.
  [[nodiscard]] int position() const { return static_cast<int>(position_); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("paddle", 1, [&] {
      archive.sync("position", position_);
      archive.sync("axis_at", axis_at_);
    });
    position_ = std::clamp(position_, std::int32_t{0}, kMost);
  }

private:
  static constexpr std::int32_t kMiddle = 128;
  static constexpr std::int32_t kTurnPerFrame = 5; // from end to end in five sixths of a second

  static std::string name(int player, const char* part) { return "P" + std::to_string(player) + " " + part; }
  static std::string group(int player) { return "Paddle " + std::to_string(player); }

  std::size_t up_;
  std::size_t down_;
  std::size_t axis_;
  std::int32_t position_ = kMiddle;
  std::int32_t axis_at_ = kMiddle;
};

// A sound pin that is high or low for each line of the picture, put into a core's synthesiser.
class LineTone {
public:
  void set_volume(int percent) { amplitude_ = percent * kLoudest / 100; }

  template <class Levels, class Synth>
  void play(const Levels& levels, int line_cycles, Synth& synth) {
    std::uint32_t time = 0;
    for (const std::uint8_t level : levels) {
      const int now = level != 0 ? amplitude_ : 0;
      if (now != last_) {
        synth.add_delta(time, now - last_, now - last_);
        last_ = now;
      }
      time += static_cast<std::uint32_t>(line_cycles);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("line_tone", 1, [&] { archive.sync("last", last_); });
  }

private:
  static constexpr int kLoudest = 16000;
  int amplitude_ = 0;
  int last_ = 0;
};

} // namespace vitrine::cores
