// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/game_port.h"

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::array<const char*, 6> kButtonNames{"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"};
constexpr int kAxisEnd = 127;
constexpr int kFullResistance = 100'000;                               // ohms
constexpr std::int64_t kShortest = kTicksPerSecond * 242 / 10'000'000; // 24.2 us
constexpr std::int64_t kTicksPerOhm = kTicksPerSecond / 1'000'000 * 11 / 1000;

} // namespace

GamePort::GamePort(emu::ControllerDefinition& controller, int joysticks) : joysticks_(joysticks) {
  for (std::size_t stick = 0; stick < static_cast<std::size_t>(joysticks); ++stick) {
    const std::string player = stick == 0 ? "P1 " : "P2 ";
    for (std::size_t i = 0; i < kButtons; ++i) {
      buttons_[stick][i] = controller.add_button(player + kButtonNames[i], "Joystick");
    }
    axes_[stick][0] = controller.add_axis(player + "Stick X", {-kAxisEnd, kAxisEnd, 0}, "Joystick");
    axes_[stick][1] = controller.add_axis(player + "Stick Y", {-kAxisEnd, kAxisEnd, 0}, "Joystick");
  }
  lengths_.fill(kNever);
}

void GamePort::update(const emu::InputFrame& input) {
  int pressed = 0;
  for (std::size_t stick = 0; stick < static_cast<std::size_t>(joysticks_); ++stick) {
    for (std::size_t axis = 0; axis < 2; ++axis) {
      const std::size_t first = axis == 0 ? 2 : 0; // left and right, or up and down
      int position = input.axis(axes_[stick][axis]);
      if (input.pressed(buttons_[stick][first])) {
        position = -kAxisEnd;
      } else if (input.pressed(buttons_[stick][first + 1])) {
        position = kAxisEnd;
      }
      const std::int64_t ohms = std::int64_t{position + kAxisEnd} * kFullResistance / (2 * kAxisEnd);
      lengths_[stick * 2 + axis] = kShortest + ohms * kTicksPerOhm;
    }
    pressed |= input.pressed(buttons_[stick][4]) ? 0x10 << stick * 2 : 0;
    pressed |= input.pressed(buttons_[stick][5]) ? 0x20 << stick * 2 : 0;
  }
  pressed_ = static_cast<std::uint8_t>(0xF0 & ~pressed);
}

std::uint8_t GamePort::read(std::int64_t time) const {
  int value = pressed_;
  for (std::size_t axis = 0; axis < lengths_.size(); ++axis) {
    if (time - triggered_ < lengths_[axis]) {
      value |= 1 << axis;
    }
  }
  return static_cast<std::uint8_t>(value);
}

std::map<std::string, std::string> GamePort::bindings() {
  std::map<std::string, std::string> result;
  for (int pad = 1; pad <= 2; ++pad) {
    const std::string player = "P" + std::to_string(pad) + " ";
    const std::string host = "Pad" + std::to_string(pad) + " ";
    result[player + "Up"] = host + "Up";
    result[player + "Down"] = host + "Down";
    result[player + "Left"] = host + "Left";
    result[player + "Right"] = host + "Right";
    result[player + "Fire 1"] = host + "A";
    result[player + "Fire 2"] = host + "B";
  }
  return result;
}

void GamePort::sync_state(emu::StateArchive& archive) {
  archive.section("game_port", 1, [&] {
    archive.sync_array("lengths", std::span(lengths_));
    archive.sync("pressed", pressed_);
    archive.sync("triggered", triggered_);
  });
}

} // namespace vitrine::cores::ibmpc
