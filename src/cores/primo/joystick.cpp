// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the adapter's circuit diagram as kept at primo.homeserver.hu.

#include "cores/primo/joystick.h"

namespace vitrine::cores::primo {
namespace {

// The monostable's 20 kOhm and 47 nF, by the 74LS123's data sheet: 0.37 RC, in 15 MHz clocks.
constexpr std::int64_t kClearAfter = 15 * 348;

// The contacts in the order of the multiplexers' inputs.
constexpr std::array<const char*, 5> kContacts = {"Left", "Down", "Right", "Up", "Fire"};

std::string control(std::size_t stick, std::size_t contact) {
  return "P" + std::to_string(stick + 1) + " " + kContacts[contact];
}

} // namespace

void Joysticks::add_buttons(emu::ControllerDefinition& controller) {
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    buttons_[index] = controller.add_button(control(index / kContacts.size(), index % kContacts.size()), "Joystick");
  }
}

void Joysticks::sample(const emu::InputFrame& input) {
  contacts_ = {};
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    if (input.pressed(buttons_[index])) {
      auto& contacts = contacts_[index / kContacts.size()];
      contacts = static_cast<std::uint8_t>(contacts | (1 << (index % kContacts.size())));
    }
  }
}

void Joysticks::time_out(std::int64_t now) {
  if (now >= clears_at_) {
    count_ = 0;
  }
}

void Joysticks::clock(bool level, std::int64_t now) {
  if (level == level_) {
    return;
  }
  level_ = level;
  time_out(now);
  if (level) {
    clears_at_ = now + kClearAfter;
  } else if (now < clears_at_) {
    count_ = (count_ + 1) & 7;
  }
}

bool Joysticks::line(std::size_t stick, std::int64_t now) {
  time_out(now);
  return ((contacts_[stick] >> count_) & 1) == 0;
}

void Joysticks::sync_state(emu::StateArchive& archive) {
  archive.section("joysticks", 1, [&] {
    archive.sync_array("contacts", std::span(contacts_));
    archive.sync("level", level_);
    archive.sync("count", count_);
    archive.sync("clears_at", clears_at_);
  });
}

std::map<std::string, std::string> Joysticks::bindings() {
  constexpr std::array<const char*, 5> kPad = {"DPad Left", "DPad Down", "DPad Right", "DPad Up", "A"};
  constexpr std::array<const char*, 5> kKeypad = {"Keypad 4", "Keypad 2", "Keypad 6", "Keypad 8", "Keypad 0"};
  std::map<std::string, std::string> out;
  for (std::size_t contact = 0; contact < kContacts.size(); ++contact) {
    out[control(0, contact)] = std::string(kKeypad[contact]) + ", Pad1 " + kPad[contact];
    out[control(1, contact)] = std::string("Pad2 ") + kPad[contact];
  }
  return out;
}

} // namespace vitrine::cores::primo
