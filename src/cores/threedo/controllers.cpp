// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/threedo/controllers.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::threedo {

namespace {

constexpr std::array<const char*, 11> kPadButtons = {"Down", "Up",   "Right", "Left", "A", "B",
                                                     "C",    "Play", "Stop",  "R",    "L"};
// As the joystick sends them, from the highest bit down.
constexpr std::array<const char*, 12> kStickButtons = {"Trigger",   "A",        "B",    "C",    "Hat Up", "Hat Down",
                                                       "Hat Right", "Hat Left", "Play", "Stop", "L",      "R"};
constexpr std::array<const char*, 3> kStickAxes = {"Stick X", "Stick Y", "Throttle"};
constexpr std::array<const char*, 4> kMouseButtons = {"Mouse Left", "Mouse Middle", "Mouse Right", "Mouse Shift"};
constexpr std::array<const char*, 3> kGunButtons = {"Gun Trigger", "Gun Option", "Gun Offscreen"};
constexpr std::size_t kGunTrigger = 0;
constexpr std::size_t kGunOption = 1;
constexpr std::size_t kGunAway = 2; // pointed past the screen, as for loading

constexpr std::uint8_t kMouseId = 0x49;
constexpr std::uint8_t kGunId = 0x4D;
constexpr std::array<std::uint8_t, 3> kStickId = {0x01, 0x7B, 0x08}; // the last is how many bytes follow, less one

constexpr int kAimMost = 1023;
constexpr int kStickMost = 1023; // ten bits
constexpr int kMouseMost = 511;  // and a sign

constexpr unsigned byte_of(unsigned value, unsigned shift) { return value >> shift & 0xFF; }

} // namespace

Hand::Kind Hand::kind_of(std::string_view setting) {
  if (setting == "Mouse") {
    return Kind::Mouse;
  }
  if (setting == "Gun") {
    return Kind::Gun;
  }
  return setting == "Stick" ? Kind::Stick : Kind::Pad;
}

Hand::Hand(emu::ControllerDefinition& controller, int player, Kind kind) : kind_(kind) {
  const std::string start = "P" + std::to_string(player) + " ";
  const auto add_buttons = [&](std::span<const char* const> names, const char* group) {
    for (const char* name : names) {
      buttons_.push_back(controller.add_button(start + name, group));
    }
  };
  switch (kind) {
  case Kind::Pad:
    add_buttons(kPadButtons, "Controls");
    break;
  case Kind::Mouse:
    add_buttons(kMouseButtons, "Mouse");
    axes_ = {controller.add_axis(start + "Mouse X", {-127, 127, 0}, "Mouse"),
             controller.add_axis(start + "Mouse Y", {-127, 127, 0}, "Mouse")};
    break;
  case Kind::Gun:
    add_buttons(kGunButtons, "Light gun");
    axes_ = {controller.add_axis(start + "Gun X", {0, kAimMost, kAimMost / 2}, "Light gun"),
             controller.add_axis(start + "Gun Y", {0, kAimMost, kAimMost / 2}, "Light gun")};
    break;
  case Kind::Stick:
    add_buttons(kStickButtons, "Joystick");
    for (const char* name : kStickAxes) {
      axes_.push_back(controller.add_axis(start + name, {0, kStickMost, (kStickMost + 1) / 2}, "Joystick"));
    }
    break;
  }
}

void Hand::sample(const emu::InputFrame& input, bool was_read) {
  held_ = 0;
  for (std::size_t button = 0; button < buttons_.size(); ++button) {
    if (input.pressed(buttons_[button])) {
      held_ = static_cast<std::uint16_t>(held_ | 1U << button);
    }
  }
  for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
    const std::int32_t place = input.axis(axes_[axis]);
    if (kind_ == Kind::Mouse) {
      places_[axis] = std::clamp((was_read ? 0 : places_[axis]) + place, -kMouseMost, kMouseMost);
    } else {
      places_[axis] = place;
    }
  }
}

void Hand::send(std::vector<std::uint8_t>& bytes) const {
  switch (kind_) {
  case Kind::Pad:
    return send_pad(bytes);
  case Kind::Mouse:
    return send_mouse(bytes);
  case Kind::Gun:
    return send_gun(bytes);
  case Kind::Stick:
    return send_stick(bytes);
  }
}

// Bit 15 says that it is a pad; the buttons follow from bit 12 down.
void Hand::send_pad(std::vector<std::uint8_t>& bytes) const {
  constexpr unsigned kPad = 0x8000;
  constexpr std::size_t kFirst = 12;
  unsigned word = kPad;
  for (std::size_t button = 0; button < kPadButtons.size(); ++button) {
    word |= held(button) ? 1U << (kFirst - button) : 0U;
  }
  bytes.push_back(static_cast<std::uint8_t>(byte_of(word, 8)));
  bytes.push_back(static_cast<std::uint8_t>(byte_of(word, 0)));
}

// Four buttons, then ten bits each for the way down and the way to the right.
void Hand::send_mouse(std::vector<std::uint8_t>& bytes) const {
  unsigned word = kMouseId;
  for (std::size_t button = 0; button < kMouseButtons.size(); ++button) {
    word = word << 1 | (held(button) ? 1U : 0U);
  }
  constexpr unsigned kTenBits = 0x3FF;
  word = word << 10 | (static_cast<unsigned>(places_[1]) & kTenBits);
  word = word << 10 | (static_cast<unsigned>(places_[0]) & kTenBits);
  for (const unsigned shift : {24U, 16U, 8U, 0U}) {
    bytes.push_back(static_cast<std::uint8_t>(byte_of(word, shift)));
  }
}

// The gun counts from the field's start until it sees the beam, and sends the count with the number of lines on which
// it did: nought when it points elsewhere. The system's example turns the count into a place by these same numbers.
void Hand::send_gun(std::vector<std::uint8_t>& bytes) const {
  constexpr int kFieldStart = 12835; // ticks before the picture's first line
  constexpr int kTenLines = 12707;   // ticks
  constexpr int kLineShown = 1030;   // ticks of a line's 320 pixels
  constexpr int kLines = 240;
  constexpr unsigned kLinesSeen = 8;
  const bool away = held(kGunAway);
  const int y = places_[1] * (kLines - 1) / kAimMost;
  const int count = kFieldStart + (y * kTenLines + 9) / 10 + places_[0] * (kLineShown - 1) / kAimMost;
  // Five buttons, two bits of nothing, twenty of the count and five of the lines
  unsigned word = (held(kGunTrigger) || away ? 1U << 31 : 0U) | (held(kGunOption) ? 1U << 27 : 0U);
  if (!away) {
    word |= static_cast<unsigned>(count) << 5 | kLinesSeen;
  }
  bytes.push_back(kGunId);
  for (const unsigned shift : {24U, 16U, 8U, 0U}) {
    bytes.push_back(static_cast<std::uint8_t>(byte_of(word, shift)));
  }
}

// Three places of ten bits, two bits that are always 10, twelve buttons and four bits of nothing.
void Hand::send_stick(std::vector<std::uint8_t>& bytes) const {
  std::uint64_t word = 0;
  for (const std::int32_t place : places_) {
    word = word << 10 | static_cast<std::uint64_t>(place);
  }
  word = word << 2 | 2U;
  for (std::size_t button = 0; button < kStickButtons.size(); ++button) {
    word = word << 1 | (held(button) ? 1U : 0U);
  }
  word <<= 4;
  bytes.insert(bytes.end(), kStickId.begin(), kStickId.end());
  for (int shift = 40; shift >= 0; shift -= 8) {
    bytes.push_back(static_cast<std::uint8_t>(word >> shift & 0xFF));
  }
}

void Hand::sync_state(emu::StateArchive& archive) {
  archive.sync("held", held_);
  archive.sync_array("places", std::span(places_));
}

} // namespace vitrine::cores::threedo
