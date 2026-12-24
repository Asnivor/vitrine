// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME src/mame/sinclair/sprinter.cpp (the Spectrum's keys on a PC's keyboard, the joypads' phases)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sprinter/input.h"

#include <span>
#include <string>

namespace vitrine::cores::sprinter {
namespace {

constexpr std::uint8_t kCaps = 1;
constexpr std::uint8_t kSymbol = 2;

struct SpectrumKey {
  const char* name; // of the PC's key
  std::uint8_t row;
  std::uint8_t column;
  std::uint8_t shifts = 0; // that go down with it
};

constexpr SpectrumKey kSpectrumKeys[] = {
    {"Left Shift", 0, 0},        {"Right Shift", 0, 0},        {"Z", 0, 1},
    {"X", 0, 2},                 {"C", 0, 3},                  {"V", 0, 4},
    {"\\", 0, 1, kSymbol},       {"/", 0, 4, kSymbol},         {"Pad /", 0, 4, kSymbol},
    {"A", 1, 0},                 {"S", 1, 1},                  {"D", 1, 2},
    {"F", 1, 3},                 {"G", 1, 4},                  {"`", 1, 0, kSymbol},
    {"Q", 2, 0},                 {"W", 2, 1},                  {"E", 2, 2},
    {"R", 2, 3},                 {"T", 2, 4},                  {"Home", 2, 0, kSymbol},
    {"Insert", 2, 1, kSymbol},   {"End", 2, 2, kSymbol},       {"1", 3, 0},
    {"2", 3, 1},                 {"3", 3, 2},                  {"4", 3, 3},
    {"5", 3, 4},                 {"F1", 3, 0},                 {"F2", 3, 1},
    {"F3", 3, 2},                {"F4", 3, 3},                 {"F5", 3, 4},
    {"Tab", 3, 0, kCaps},        {"Caps Lock", 3, 1, kCaps},   {"Page Up", 3, 2, kCaps},
    {"Page Down", 3, 3, kCaps},  {"Left", 3, 4, kCaps},        {"Pad 4", 3, 4, kCaps},
    {"0", 4, 0},                 {"9", 4, 1},                  {"8", 4, 2},
    {"7", 4, 3},                 {"6", 4, 4},                  {"F10", 4, 0},
    {"F9", 4, 1},                {"F8", 4, 2},                 {"F7", 4, 3},
    {"F6", 4, 4},                {"Backspace", 4, 0, kCaps},   {"Delete", 4, 1, kCaps},
    {"Right", 4, 2, kCaps},      {"Pad 6", 4, 2, kCaps},       {"Up", 4, 3, kCaps},
    {"Pad 8", 4, 3, kCaps},      {"Down", 4, 4, kCaps},        {"Pad 2", 4, 4, kCaps},
    {"]", 4, 1, kSymbol},        {"[", 4, 2, kSymbol},         {"P", 5, 0},
    {"O", 5, 1},                 {"I", 5, 2},                  {"U", 5, 3},
    {"Y", 5, 4},                 {"'", 5, 0, kSymbol},         {";", 5, 1, kSymbol},
    {"Enter", 6, 0},             {"Pad Enter", 6, 0},          {"L", 6, 1},
    {"K", 6, 2},                 {"J", 6, 3},                  {"H", 6, 4},
    {"=", 6, 1, kSymbol},        {"Pad +", 6, 2, kSymbol},     {"-", 6, 3, kSymbol},
    {"Pad -", 6, 3, kSymbol},    {"Space", 7, 0},              {"Esc", 7, 0, kCaps},
    {"Left Ctrl", 7, 1},         {"Right Ctrl", 7, 1},         {"Alt", 7, 1, kCaps},
    {"Right Alt", 7, 1, kCaps},  {"M", 7, 2},                  {"N", 7, 3},
    {"B", 7, 4},                 {".", 7, 2, kSymbol},         {",", 7, 3, kSymbol},
    {"Pad *", 7, 4, kSymbol},
};

// A joypad's buttons, in the order of their bits below.
constexpr const char* kPadButtons[] = {"Right", "Left", "Down", "Up",     "B", "C",
                                       "A",     "Start", "Select", "X", "Y", "Z"};
constexpr std::uint16_t kDirections = 0x000F;

} // namespace

SpectrumKeys::SpectrumKeys(const emu::ControllerDefinition& controller) {
  for (const SpectrumKey& key : kSpectrumKeys) {
    if (const auto button = controller.find_button(std::string("Key ") + key.name)) {
      contacts_.push_back({*button, key.row, static_cast<std::uint8_t>(1 << key.column), key.shifts});
    }
  }
}

void SpectrumKeys::sample(const emu::InputFrame& input) {
  rows_.fill(0);
  for (const Contact& contact : contacts_) {
    if (input.pressed(contact.button)) {
      rows_[contact.row] |= contact.bit;
      rows_[0] |= (contact.shifts & kCaps) != 0 ? std::uint8_t{0x01} : std::uint8_t{0};
      rows_[7] |= (contact.shifts & kSymbol) != 0 ? std::uint8_t{0x02} : std::uint8_t{0};
    }
  }
}

std::uint8_t SpectrumKeys::read(std::uint8_t lines) const {
  int down = 0;
  for (std::size_t row = 0; row < rows_.size(); ++row) {
    if ((lines >> row & 1) == 0) {
      down |= rows_[row];
    }
  }
  return static_cast<std::uint8_t>(~down & 0x1F);
}

Joypad::Joypad(emu::ControllerDefinition& controller, int player) {
  const std::string name = "P" + std::to_string(player) + " ";
  for (std::size_t button = 0; button < kButtons; ++button) {
    buttons_[button] = controller.add_button(name + kPadButtons[button], name + "Joypad");
  }
}

void Joypad::sample(const emu::InputFrame& input) {
  down_ = 0;
  for (std::size_t button = 0; button < kButtons; ++button) {
    if (input.pressed(buttons_[button])) {
      down_ = static_cast<std::uint16_t>(down_ | 1 << button);
    }
  }
}

std::uint8_t Joypad::read() const {
  const int more = down_ >> 6; // A, Start, Select, X, Y, Z
  switch (phase_) {
  case 1:
    return static_cast<std::uint8_t>(0x03 | (down_ & 0x0C) | (more & 0x03) << 4);
  case 5:
    return static_cast<std::uint8_t>(0x0F | (more & 0x03) << 4);
  case 6:
    return static_cast<std::uint8_t>(more >> 2 & 0x0F);
  case 7:
    return static_cast<std::uint8_t>((more & 0x03) << 4);
  default:
    return static_cast<std::uint8_t>((down_ & kDirections) | (down_ & 0x30));
  }
}

void Joypad::sync_state(emu::StateArchive& archive) { archive.sync("joypad_phase", phase_); }

KempstonMouse::KempstonMouse(const emu::ControllerDefinition& controller)
    : left_(controller.find_button("Mouse Left").value()), right_(controller.find_button("Mouse Right").value()),
      axis_x_(controller.find_axis("Mouse X").value()), axis_y_(controller.find_axis("Mouse Y").value()) {}

void KempstonMouse::sample(const emu::InputFrame& input) {
  x_ = static_cast<std::uint8_t>(x_ + input.axis(axis_x_));
  y_ = static_cast<std::uint8_t>(y_ - input.axis(axis_y_));
  buttons_ = static_cast<std::uint8_t>(0xFF ^ ((input.pressed(left_) ? 1 : 0) | (input.pressed(right_) ? 2 : 0)));
}

std::uint8_t KempstonMouse::read(std::uint8_t high) const {
  switch (high) {
  case 0xFA:
    return buttons_;
  case 0xFB:
    return x_;
  case 0xFF:
    return y_;
  default:
    return 0xFF;
  }
}

void KempstonMouse::sync_state(emu::StateArchive& archive) {
  archive.section("kempston_mouse", 1, [&] {
    archive.sync("x", x_);
    archive.sync("y", y_);
  });
}

} // namespace vitrine::cores::sprinter
