// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/apple3/game_port.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::apple3 {
namespace {

constexpr int kConverterHz = 950'000;
constexpr int kClockHz = 1'020'484;
constexpr int kCentre = 128;
constexpr int kFarthest = 255;

constexpr std::array<const char*, 4> kDirectionNames = {"Left", "Right", "Up", "Down"};

std::string player_name(std::size_t player) { return "P" + std::to_string(player + 1) + " "; }

} // namespace

GamePort::GamePort(emu::ControllerDefinition& controller) {
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string name = player_name(player);
    axes_[player][0] = controller.add_axis(name + "Stick X", {0, kFarthest, kCentre}, "Joysticks");
    axes_[player][1] = controller.add_axis(name + "Stick Y", {0, kFarthest, kCentre}, "Joysticks");
    for (std::size_t direction = 0; direction < kDirections; ++direction) {
      directions_[player][direction] = controller.add_button(name + kDirectionNames[direction], "Joysticks");
    }
    for (std::size_t button = 0; button < kButtons; ++button) {
      buttons_[player][button] = controller.add_button(name + "Button " + std::to_string(button + 1), "Joysticks");
    }
  }
  positions_.fill(kCentre);
}

void GamePort::reset() {
  line_ = 0;
  charge_ = 0;
  phase_ = 0;
  charging_ = false;
  ramping_ = false;
}

void GamePort::sample(const emu::InputFrame& input) {
  for (std::size_t player = 0; player < kPlayers; ++player) {
    for (std::size_t axis = 0; axis < 2; ++axis) {
      const bool low = input.pressed(directions_[player][axis * 2]);
      const bool high = input.pressed(directions_[player][axis * 2 + 1]);
      const int stick = std::clamp(static_cast<int>(input.axis(axes_[player][axis])), 0, kFarthest);
      positions_[player * 2 + axis] = low == high ? stick : low ? 0 : kFarthest;
    }
    for (std::size_t button = 0; button < kButtons; ++button) {
      pressed_[player * kButtons + button] = input.pressed(buttons_[player][button]);
    }
  }
}

void GamePort::tick() {
  if (!charging_ && !ramping_) {
    return;
  }
  phase_ += kConverterHz;
  if (phase_ < kClockHz) {
    return;
  }
  phase_ -= kClockHz;
  if (charging_) {
    ++charge_;
  } else if (--charge_ <= 0) {
    ramping_ = false;
  }
}

// The voltage on the line, 0 to 255. The vertical ones are the other way up; the rest have none of a joystick's.
int GamePort::chosen_line() const {
  switch (line_) {
  case 1:
    return positions_[0];
  case 2:
    return kFarthest - positions_[1];
  case 4:
    return positions_[2];
  case 5:
    return kFarthest - positions_[3];
  default:
    return kFarthest / 2;
  }
}

void GamePort::control(unsigned port) {
  // The charge that the ROM's own test waits for; a joystick is read after a longer wait than that.
  constexpr int kTestCharge = 82;
  constexpr int kSteps = 7;
  constexpr int kOffset = 100;
  const auto set_line = [&](int bit) {
    const auto mask = static_cast<std::uint8_t>(1 << bit);
    line_ = static_cast<std::uint8_t>(port % 2 != 0 ? line_ | mask : line_ & ~mask);
  };
  switch (port) {
  case 0x8:
  case 0x9:
    set_line(0);
    break;
  case 0xA:
  case 0xB:
    set_line(2);
    break;
  case 0xC:
    charge_ = 0;
    charging_ = true;
    ramping_ = false;
    break;
  case 0xD:
    if (charge_ > kTestCharge) {
      charge_ += chosen_line() * kSteps - kOffset;
    }
    charging_ = false;
    ramping_ = true;
    break;
  default:
    set_line(1);
    break;
  }
}

std::uint8_t GamePort::button(unsigned number) const {
  // The first joystick's buttons are 0 and 2, and the second's 1 and 3.
  const std::size_t index = (number % 2) * kButtons + (number / 2) % 2;
  return pressed_[index] ? 0x80 : 0x00;
}

void GamePort::sync_state(emu::StateArchive& archive) {
  archive.section("Apple3GamePort", 1, [&] {
    archive.sync_array("positions", std::span(positions_));
    archive.sync_array("pressed", std::span(pressed_));
    archive.sync("line", line_);
    archive.sync("charge", charge_);
    archive.sync("phase", phase_);
    archive.sync("charging", charging_);
    archive.sync("ramping", ramping_);
  });
}

void GamePort::add_bindings(std::map<std::string, std::string>& bindings) {
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string name = player_name(player);
    const std::string pad = "Pad" + std::to_string(player + 1) + " ";
    for (const char* direction : kDirectionNames) {
      bindings[name + direction] = pad + direction + ", " + pad + "LStick" + direction;
    }
    bindings[name + "Button 1"] = pad + "A";
    bindings[name + "Button 2"] = pad + "B";
  }
}

} // namespace vitrine::cores::apple3
