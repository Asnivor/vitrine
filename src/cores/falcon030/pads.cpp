// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/pads.h"

#include <format>

namespace vitrine::cores::falcon030 {
namespace {
constexpr int kFireA = 4; // then B, C and Option: one to a row
constexpr int kPause = 8;
constexpr int kKeypad = 9;
} // namespace

Pads::Pads(emu::ControllerDefinition& controller) {
  // the names and their order are the STE's (cores/atarist)
  static constexpr std::array<const char*, kPorts> kNames = {"A", "B"};
  for (std::size_t port = 0; port < kPorts; ++port) {
    std::size_t index = 0;
    for (const auto* button : {"Up", "Down", "Left", "Right", "Fire A", "Fire B", "Fire C", "Option", "Pause"}) {
      controls_[port][index++] =
          controller.add_button(std::format("Pad {} {}", kNames[port], button), "Enhanced joystick");
    }
  }
  for (std::size_t port = 0; port < kPorts; ++port) {
    std::size_t index = kButtons;
    for (const auto* key : {"Star", "7", "4", "1", "0", "8", "5", "2", "Hash", "9", "6", "3"}) {
      controls_[port][index++] =
          controller.add_button(std::format("Pad {} {}", kNames[port], key), "Enhanced joystick");
    }
  }
}

void Pads::update(const emu::InputFrame& input) {
  for (std::size_t port = 0; port < kPorts; ++port) {
    pressed_[port] = 0;
    for (std::size_t i = 0; i < controls_[port].size(); ++i) {
      if (input.pressed(controls_[port][i])) {
        pressed_[port] |= 1u << i;
      }
    }
  }
}

int Pads::row(std::size_t port) const {
  for (int row = 0; row < 4; ++row) {
    if ((rows_ >> (static_cast<int>(port) * 4 + row) & 1) == 0) {
      return row;
    }
  }
  return -1;
}

std::uint8_t Pads::buttons() const {
  int value = 0xff;
  for (std::size_t port = 0; port < kPorts; ++port) {
    const int now = row(port);
    const int shift = static_cast<int>(port) * 2;
    if (now == 0 && (pressed_[port] >> kPause & 1) != 0) {
      value &= ~(1 << shift);
    }
    if (now >= 0 && (pressed_[port] >> (kFireA + now) & 1) != 0) {
      value &= ~(2 << shift);
    }
  }
  return static_cast<std::uint8_t>(value);
}

std::uint8_t Pads::directions() const {
  int value = 0xff;
  for (std::size_t port = 0; port < kPorts; ++port) {
    const int now = row(port);
    if (now >= 0) {
      const int first = now == 0 ? 0 : kKeypad + (now - 1) * 4;
      value &= ~(static_cast<int>(pressed_[port] >> first & 15) << (static_cast<int>(port) * 4));
    }
  }
  return static_cast<std::uint8_t>(value);
}

void Pads::sync_state(emu::StateArchive& archive) { archive.sync("PadRows", rows_); }

} // namespace vitrine::cores::falcon030
