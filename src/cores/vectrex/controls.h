// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/vectrex/beam.h"
#include "emu/controller.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::vectrex {

// Two sockets: a control panel each, with a stick that springs back and four buttons in a row. A light pen goes into
// the second one instead.
class Controls {
public:
  explicit Controls(emu::ControllerDefinition& controller, bool pen) : pen_(pen) {
    for (std::size_t player = 0; player < (pen ? 1u : 2u); ++player) {
      const std::string name = "P" + std::to_string(player + 1);
      Panel& panel = panels_[player];
      for (std::size_t way = 0; way < kWays.size(); ++way) {
        panel.ways[way] = controller.add_button(name + " " + kWays[way], name);
      }
      for (std::size_t button = 0; button < panel.buttons.size(); ++button) {
        panel.buttons[button] = controller.add_button(name + " Button " + std::to_string(button + 1), name);
      }
      panel.across = controller.add_axis(name + " Horizontal", {-128, 127, 0}, name);
      panel.up = controller.add_axis(name + " Vertical", {-128, 127, 0}, name);
    }
    if (pen) {
      touch_ = controller.add_button("Light Pen Touch", "Light Pen");
      pen_x_ = controller.add_axis("Light Pen X", {0, kPenSteps, kPenSteps / 2}, "Light Pen");
      pen_y_ = controller.add_axis("Light Pen Y", {0, kPenSteps, kPenSteps / 2}, "Light Pen");
    }
  }

  void sample(const emu::InputFrame& input) {
    lines_ = 0xFF;
    for (std::size_t player = 0; player < (pen_ ? 1u : 2u); ++player) {
      const Panel& panel = panels_[player];
      for (std::size_t button = 0; button < panel.buttons.size(); ++button) {
        if (input.pressed(panel.buttons[button])) {
          lines_ = static_cast<std::uint8_t>(lines_ & ~(1u << (player * 4 + button)));
        }
      }
      pots_[player * 2] = pushed(input, panel.ways[2], panel.ways[3], panel.across);
      // An axis has down positive, as everywhere; the console has up
      pots_[player * 2 + 1] = std::clamp(-pushed(input, panel.ways[0], panel.ways[1], panel.up), -128, 127);
    }
    touching_ = pen_ && input.pressed(touch_);
    if (pen_) {
      place_[0] = input.axis(pen_x_) * 2 * Beam::kHalfWidth / kPenSteps - Beam::kHalfWidth;
      place_[1] = Beam::kHalfHeight - input.axis(pen_y_) * 2 * Beam::kHalfHeight / kPenSteps;
    }
  }

  // The buttons, low when pressed: the first panel's in the lower half.
  [[nodiscard]] std::uint8_t lines() const { return lines_; }
  // Two for each panel: across and up.
  [[nodiscard]] int pot(std::size_t index) const { return pots_[index]; }

  [[nodiscard]] bool pen_sees(const Beam& beam) const {
    constexpr int kSight = 900;
    return touching_ && beam.shines_on(place_[0], place_[1], kSight);
  }

  [[nodiscard]] static std::map<std::string, std::string> bindings() {
    std::map<std::string, std::string> all;
    constexpr std::array<const char*, 4> kSecondWays = {"I", "K", "J", "L"};
    constexpr std::array<std::array<const char*, 4>, 2> kButtons = {{{"Z", "X", "C", "V"}, {"1", "2", "3", "4"}}};
    constexpr std::array<const char*, 4> kPad = {"X", "Y", "B", "A"}; // the outermost, fire in most games, is A
    for (std::size_t player = 0; player < 2; ++player) {
      const std::string name = "P" + std::to_string(player + 1) + " ";
      const std::string pad = "Pad" + std::to_string(player + 1) + " ";
      for (std::size_t way = 0; way < kWays.size(); ++way) {
        const std::string to = kWays[way];
        all[name + to] =
            (player == 0 ? to : std::string(kSecondWays[way])) + ", " + pad + to + ", " + pad + "LStick" + to;
      }
      for (std::size_t button = 0; button < kPad.size(); ++button) {
        all[name + "Button " + std::to_string(button + 1)] =
            std::string(kButtons[player][button]) + ", " + pad + kPad[button];
      }
    }
    all["P1 Button 4"] += ", Space";
    all["Light Pen Touch"] = "Mouse Left";
    return all;
  }

  [[nodiscard]] static constexpr std::size_t pots() { return 4; }

private:
  static constexpr std::array<const char*, 4> kWays = {"Up", "Down", "Left", "Right"};
  static constexpr int kPenSteps = 1023;

  struct Panel {
    std::array<std::size_t, 4> ways{};
    std::array<std::size_t, 4> buttons{};
    std::size_t across = 0;
    std::size_t up = 0;
  };

  [[nodiscard]] static int pushed(const emu::InputFrame& input, std::size_t less, std::size_t more, std::size_t axis) {
    const bool least = input.pressed(less);
    const bool most = input.pressed(more);
    return least == most ? input.axis(axis) : least ? -128 : 127;
  }

  bool pen_;
  std::array<Panel, 2> panels_{};
  std::size_t touch_ = 0;
  std::size_t pen_x_ = 0;
  std::size_t pen_y_ = 0;

  // As sampled each frame (not state)
  std::uint8_t lines_ = 0xFF;
  std::array<int, 4> pots_{};
  bool touching_ = false;
  std::array<int, 2> place_{};
};

} // namespace vitrine::cores::vectrex
