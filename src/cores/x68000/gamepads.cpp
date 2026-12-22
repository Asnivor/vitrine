// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/gamepads.h"

#include "cores/x68000/video.h"

#include <format>

namespace vitrine::cores::x68000 {
namespace {

enum Button { kUp, kDown, kLeft, kRight, kA, kB, kC, kX, kY, kZ, kStart, kMode };
constexpr const char* kNames[] = {"Up", "Down", "Left", "Right", "A", "B", "C", "X", "Y", "Z", "Start", "Mode"};
constexpr const char* kHosts[] = {"Up", "Down", "Left", "Right", "A", "B", "RB", "X", "Y", "LB", "Start", "Back"};
// The pad forgets a sequence of select pulses after 1.5 ms.
constexpr std::int64_t kPadTimeout = kTicksPerSecond * 3 / 2000;

} // namespace

Gamepads::Gamepads(emu::ControllerDefinition& controller, Kind first, Kind second) : kinds_{first, second} {
  for (std::size_t port = 0; port < 2; ++port) {
    for (std::size_t button = 0; button < kButtons; ++button) {
      controls_[port][button] = controller.add_button(std::format("P{} {}", port + 1, kNames[button]),
                                                      std::format("Joystick {}", port + 1));
    }
  }
}

void Gamepads::reset() {
  common_.fill(false);
  strobes_.fill(0);
  strobe_time_.fill(0);
  pulled_ = 0;
}

void Gamepads::update(const emu::InputFrame& input) {
  for (std::size_t port = 0; port < 2; ++port) {
    std::uint16_t pressed = 0;
    for (std::size_t button = 0; button < kButtons; ++button) {
      if (input.pressed(controls_[port][button])) {
        pressed |= static_cast<std::uint16_t>(1 << button);
      }
    }
    pressed_[port] = pressed;
  }
}

void Gamepads::set_common(int port, bool high, std::int64_t time) {
  const auto at = static_cast<std::size_t>(port);
  if (common_[at] == high) {
    return;
  }
  common_[at] = high;
  if (time - strobe_time_[at] > kPadTimeout) {
    strobes_[at] = 0;
  }
  strobe_time_[at] = time;
  if (!high) {
    strobes_[at] = static_cast<std::uint8_t>((strobes_[at] + 1) & 7);
  }
}

std::uint8_t Gamepads::read(int port, std::int64_t time) {
  const auto at = static_cast<std::size_t>(port);
  const int pressed = pressed_[at];
  const auto held = [pressed](Button button, int bit) { return (pressed >> button & 1) != 0 ? bit : 0; };
  int low = 0;
  if (kinds_[at] == Kind::Joystick && !common_[at]) {
    // The common pin is the switches' ground: high, none of them does anything.
    low = (pressed & 15) | held(kA, 0x20) | held(kB, 0x40);
  } else if (kinds_[at] == Kind::SixButton) {
    if (time - strobe_time_[at] > kPadTimeout) {
      strobes_[at] = 0;
    }
    if (common_[at]) {
      low = strobes_[at] == 3 ? held(kZ, 1) | held(kY, 2) | held(kX, 4) | held(kMode, 8) : pressed & 15;
      low |= held(kB, 0x20) | held(kC, 0x40);
    } else {
      low = strobes_[at] == 3 ? 0x0F : strobes_[at] == 4 ? 0 : (pressed & 3) | 0x0C;
      low |= held(kA, 0x20) | held(kStart, 0x40);
    }
  }
  if (port == 0) {
    low |= pulled_;
  }
  return static_cast<std::uint8_t>(0xFF & ~low);
}

std::map<std::string, std::string> Gamepads::bindings() {
  std::map<std::string, std::string> result;
  for (int port = 1; port <= 2; ++port) {
    for (std::size_t button = 0; button < kButtons; ++button) {
      std::string binding = std::format("Pad{} {}", port, kHosts[button]);
      if (button < 4) {
        binding += std::format(", Pad{} LStick{}", port, kHosts[button]);
      }
      result[std::format("P{} {}", port, kNames[button])] = std::move(binding);
    }
  }
  return result;
}

void Gamepads::sync_state(emu::StateArchive& archive) {
  archive.section("gamepads", 1, [&] {
    archive.sync_array("pressed", std::span(pressed_));
    archive.sync_array("common", std::span(common_));
    archive.sync_array("strobes", std::span(strobes_));
    archive.sync_array("strobe_time", std::span(strobe_time_));
    archive.sync("pulled", pulled_);
  });
}

} // namespace vitrine::cores::x68000
