// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c64/control_ports.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::c64 {

void ControlPorts::add_settings(emu::SettingsSchema& schema) {
  for (const char* port : {"1", "2"}) {
    schema.add_enum(std::string("port") + port, std::string("Control port ") + port,
                    std::string("What is plugged into control port ") + port +
                        ": a joystick, a pair of paddles (each a knob and a fire button; moving the pointer across the "
                        "picture turns paddle X, up and down paddle Y, and its buttons fire them; most paddle games "
                        "read port 1's), or Commodore's 1351 mouse in its proportional mode (GEOS, art programs: the "
                        "host's mouse moves it; most read it on port 1).",
                    "Joystick", {{"Joystick", "Joystick"}, {"Paddles", "Paddles"}, {"Mouse", "1351 mouse"}});
  }
}

void ControlPorts::add_bindings(std::map<std::string, std::string>& bindings) {
  for (const std::string port : {"P1 ", "P2 "}) {
    bindings[port + "Paddle X Fire"] = bindings[port + "Mouse Left"] = "Mouse Left";
    bindings[port + "Paddle Y Fire"] = bindings[port + "Mouse Right"] = "Mouse Right";
  }
}

ControlPorts::ControlPorts(const emu::SettingsValues& sync) {
  for (std::size_t p = 0; p < 2; ++p) {
    const auto& kind = sync.get_string(p == 0 ? "port1" : "port2");
    ports_[p].kind = kind == "Paddles" ? Kind::Paddles : kind == "Mouse" ? Kind::Mouse : Kind::Joystick;
  }
}

void ControlPorts::add_controls(emu::ControllerDefinition& controls) {
  for (std::size_t p = 0; p < 2; ++p) {
    auto& port = ports_[p];
    const auto number = std::to_string(p + 1);
    if (port.kind == Kind::Paddles) { // two knobs (the pointer turns X), each with its fire button
      const auto name = "P" + number + " Paddle ", category = "Paddles " + number;
      port.x = controls.add_axis(name + "X", {0, 255, 128}, category);
      port.y = controls.add_axis(name + "Y", {0, 255, 128}, category);
      port.first = controls.add_button(name + "X Fire", category);
      port.second = controls.add_button(name + "Y Fire", category);
    } else if (port.kind == Kind::Mouse) { // its movement since the last frame
      const auto name = "P" + number + " Mouse ";
      port.x = controls.add_axis(name + "X", {-127, 127, 0}, "Mouse");
      port.y = controls.add_axis(name + "Y", {-127, 127, 0}, "Mouse");
      port.first = controls.add_button(name + "Left", "Mouse");
      port.second = controls.add_button(name + "Right", "Mouse");
    }
  }
}

std::optional<ControlPorts::Reading> ControlPorts::read(std::size_t number, const emu::InputFrame& input) {
  auto& port = ports_[number];
  const auto lines = [&](int first, int second) {
    return static_cast<std::uint8_t>((input.pressed(port.first) ? first : 0) |
                                     (input.pressed(port.second) ? second : 0));
  };
  switch (port.kind) {
  case Kind::Paddles: {
    // A knob turned right counts lower (as VICE's paddles): the pointer's right edge is 0. The buttons are on the
    // joystick's left and right lines.
    const auto pot = [&](std::size_t axis) {
      return static_cast<std::uint8_t>(255 - std::clamp(input.axis(axis), 0, 255));
    };
    return Reading{pot(port.x), pot(port.y), lines(0x04, 0x08)};
  }
  case Kind::Mouse: {
    // The 1351 counts its position (Y up the screen) and gives it, modulo 64, in the pots' bits 1-6; a driver takes the
    // difference from its last read. The left button is on the fire line, the right on up.
    auto& at = port.position;
    at[0] = static_cast<std::uint8_t>(at[0] + input.axis(port.x));
    at[1] = static_cast<std::uint8_t>(at[1] - input.axis(port.y));
    return Reading{static_cast<std::uint8_t>((at[0] & 0x3F) << 1), static_cast<std::uint8_t>((at[1] & 0x3F) << 1),
                   lines(0x10, 0x01)};
  }
  case Kind::Joystick:
    break;
  }
  return std::nullopt;
}

void PotMeter::reset(std::uint64_t now) {
  latch_ = pending_ = {0xFF, 0xFF};
  time_ = now;
}

std::array<std::uint8_t, 2> PotMeter::selected(int select) const {
  std::array<std::uint8_t, 2> v{0xFF, 0xFF}; // both ports: their pots in parallel, the lower count; neither: nothing
  for (std::size_t p = 0; p < 2; ++p) {
    if ((select & (1 << p)) != 0) {
      v[0] = std::min(v[0], pots_[p][0]);
      v[1] = std::min(v[1], pots_[p][1]);
    }
  }
  return v;
}

void PotMeter::advance(std::uint64_t now, int select) {
  // The pots and the select lines are taken as the counting starts; nothing changes them between calls.
  if (now <= time_) {
    return;
  }
  if (now - time_ > 1024) {
    pending_ = latch_ = selected(select); // (a whole round or more with the same pots)
    time_ = now;
    return;
  }
  while (true) {
    const std::uint64_t phase = time_ & 511;
    const std::uint64_t next = time_ - phase + (phase < 256 ? 256 : 512);
    if (next > now) {
      break;
    }
    time_ = next;
    if ((next & 511) == 256) {
      pending_ = selected(select);
    } else {
      latch_ = pending_;
    }
  }
  time_ = now;
}

void PotMeter::sync_state(emu::StateArchive& archive) {
  archive.sync_array("pot_latch", std::span(latch_));
  archive.sync_array("pot_pending", std::span(pending_));
  archive.sync("pot_time", time_);
}

} // namespace vitrine::cores::c64
