// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898 src/towns/gameport/gameport.cpp (how the pads and the mouse answer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/gamepads.h"

#include "cores/fmtowns/clock.h"

#include <algorithm>
#include <format>

namespace vitrine::cores::fmtowns {
namespace {

enum Button { kUp, kDown, kLeft, kRight, kA, kB, kC, kX, kY, kZ, kSelect, kRun, kZoom };
constexpr const char* kNames[] = {"Up", "Down", "Left", "Right", "A", "B", "C", "X", "Y", "Z", "Select", "Run", "Zoom"};
constexpr const char* kHosts[] = {"Up", "Down", "Left", "Right", "A",    "B",     "RB",
                                  "X",  "Y",    "LB",   "Back",  "Start", "RStick"};

// The mouse starts again from its first four bits when it hasn't been asked for a while.
constexpr std::int64_t kMouseTimeout = kMillisecond;

} // namespace

Gamepads::Kind Gamepads::kind_from(std::string_view name) {
  return name == "pad"          ? Kind::Pad
         : name == "marty"      ? Kind::MartyPad
         : name == "six_button" ? Kind::SixButton
         : name == "mouse"      ? Kind::Mouse
                                : Kind::None;
}

Gamepads::Gamepads(emu::ControllerDefinition& controller, Kind first, Kind second) {
  ports_[0].kind = first;
  ports_[1].kind = second;
  for (std::size_t port = 0; port < 2; ++port) {
    ports_[port].controls.fill(kNone);
    const Kind kind = ports_[port].kind;
    if (kind == Kind::None || kind == Kind::Mouse) {
      continue;
    }
    for (std::size_t button = 0; button < kButtons; ++button) {
      const bool six = button >= kC && button <= kZ;
      if ((six && kind != Kind::SixButton) || (button == kZoom && kind != Kind::MartyPad)) {
        continue;
      }
      ports_[port].controls[button] =
          controller.add_button(std::format("P{} {}", port + 1, kNames[button]), std::format("Pad {}", port + 1));
    }
  }
  if (first == Kind::Mouse || second == Kind::Mouse) {
    mouse_buttons_ = {controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Right", "Mouse")};
    mouse_axes_ = {controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
                   controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
  }
}

void Gamepads::reset() {
  for (Port& port : ports_) {
    port.pressed = 0;
    port.common = false;
    port.triggers = 3;
    port.x = port.y = port.sent_x = port.sent_y = 0;
    port.nibble = 0;
    port.last_read = 0;
  }
}

void Gamepads::update(const emu::InputFrame& input) {
  for (Port& port : ports_) {
    if (port.kind == Kind::Mouse) {
      port.pressed = static_cast<std::uint16_t>((input.pressed(mouse_buttons_[0]) ? 1 << kA : 0) |
                                                (input.pressed(mouse_buttons_[1]) ? 1 << kB : 0));
      port.x = std::clamp(port.x + input.axis(mouse_axes_[0]), -127, 127);
      port.y = std::clamp(port.y + input.axis(mouse_axes_[1]), -127, 127);
      continue;
    }
    port.pressed = 0;
    for (std::size_t button = 0; button < kButtons; ++button) {
      if (port.controls[button] != kNone && input.pressed(port.controls[button])) {
        port.pressed |= static_cast<std::uint16_t>(1 << button);
      }
    }
  }
}

void Gamepads::write(std::uint8_t value) {
  for (std::size_t at = 0; at < 2; ++at) {
    Port& port = ports_[at];
    const bool common = (value >> (4 + at) & 1) != 0;
    // Each change of the common line brings the mouse's next four bits: the high ones when it is up.
    if (common != port.common && ((port.nibble & 1) != 0) == common) {
      port.nibble = (port.nibble + 1) & 3;
    }
    port.common = common;
    port.triggers = value >> (at * 2) & 3;
  }
}

std::uint8_t Gamepads::read_mouse(Port& port, std::int64_t time) {
  if (time - port.last_read > kMouseTimeout) {
    port.nibble = 0;
  }
  port.last_read = time;
  switch (port.nibble) {
  case 0:
    // It counts what has moved since, leftward and upward.
    port.sent_x = -port.x;
    port.sent_y = -port.y;
    return port.sent_x >> 4 & 15;
  case 1: return port.sent_x & 15;
  case 2: return port.sent_y >> 4 & 15;
  default:
    port.x = 0;
    port.y = 0;
    return port.sent_y & 15;
  }
}

std::uint8_t Gamepads::read(int index, std::int64_t time) {
  Port& port = ports_[static_cast<std::size_t>(index)];
  const auto held = [&port](Button button) { return (port.pressed >> button & 1) != 0; };
  int value = 0x3F;
  bool common = port.common;
  switch (port.kind) {
  case Kind::None: break;
  case Kind::Mouse: value = 0x30 | read_mouse(port, time); break;
  case Kind::SixButton:
    if (port.common) {
      value &= ~((held(kZ) ? 1 : 0) | (held(kY) ? 2 : 0) | (held(kX) ? 4 : 0) | (held(kC) ? 8 : 0));
      break;
    }
    [[fallthrough]];
  case Kind::Pad:
  case Kind::MartyPad:
    value &= ~(port.pressed & 15);
    if (held(kRun)) {
      value &= ~0x0C;
    }
    if (held(kSelect)) {
      value &= ~0x03;
    }
    if (port.kind == Kind::MartyPad) {
      common = port.common && held(kZoom);
    }
    break;
  }
  if (held(kA)) {
    value &= ~0x10;
  }
  if (held(kB)) {
    value &= ~0x20;
  }
  value &= 0x0F | port.triggers << 4;
  return static_cast<std::uint8_t>(value | (common ? 0x40 : 0));
}

std::map<std::string, std::string> Gamepads::bindings() {
  std::map<std::string, std::string> result{{"Mouse Left", "Mouse Left"}, {"Mouse Right", "Mouse Right"}};
  for (int port = 1; port <= 2; ++port) {
    for (std::size_t button = 0; button < kButtons; ++button) {
      std::string binding = std::format("Pad{} {}", port, kHosts[button]);
      if (button <= kRight) {
        binding += std::format(", Pad{} LStick{}", port, kHosts[button]);
      }
      result[std::format("P{} {}", port, kNames[button])] = std::move(binding);
    }
  }
  return result;
}

void Gamepads::sync_state(emu::StateArchive& archive) {
  archive.section("gamepads", 1, [&] {
    for (Port& port : ports_) {
      archive.sync("pressed", port.pressed);
      archive.sync("common", port.common);
      archive.sync("triggers", port.triggers);
      archive.sync("x", port.x);
      archive.sync("y", port.y);
      archive.sync("sent_x", port.sent_x);
      archive.sync("sent_y", port.sent_y);
      archive.sync("nibble", port.nibble);
      archive.sync("last_read", port.last_read);
    }
  });
}

} // namespace vitrine::cores::fmtowns
