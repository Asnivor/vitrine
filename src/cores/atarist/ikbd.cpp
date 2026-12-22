// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Olivier Galibert
// Derived from: MAME src/mame/atari/stkbd.cpp @ ad5ea3d (key matrix and port wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/ikbd.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores::atarist {
namespace {
struct Key {
  int contact;
  int row;
  const char* label;
  const char* host;
  float width;
};

// Contacts are eight times the row-select pin plus the P1 column bit.
constexpr Key kKeys[] = {
    {16, 0, "F1", "", 1},
    {24, 0, "F2", "", 1},
    {32, 0, "F3", "", 1},
    {40, 0, "F4", "", 1},
    {48, 0, "F5", "", 1},
    {56, 0, "F6", "", 1},
    {64, 0, "F7", "", 1},
    {72, 0, "F8", "", 1},
    {80, 0, "F9", "", 1},
    {88, 0, "F10", "", 1},
    {41, 1, "Esc", "Esc", 1},
    {42, 1, "1", "1", 1},
    {49, 1, "2", "2", 1},
    {50, 1, "3", "3", 1},
    {57, 1, "4", "4", 1},
    {58, 1, "5", "5", 1},
    {65, 1, "6", "6", 1},
    {66, 1, "7", "7", 1},
    {73, 1, "8", "8", 1},
    {74, 1, "9", "9", 1},
    {81, 1, "0", "0", 1},
    {82, 1, "-", "-", 1},
    {89, 1, "=", "=", 1},
    {90, 1, "`", "`", 1},
    {97, 1, "Backspace", "Backspace", 2},
    {96, 1, "Help", "PageUp", 1},
    {104, 1, "Undo", "PageDown", 1},
    {112, 1, "Keypad (", "", 1},
    {113, 1, "Keypad )", "", 1},
    {120, 1, "Keypad /", "Keypad /", 1},
    {121, 1, "Keypad *", "Keypad *", 1},
    {43, 2, "Tab", "Tab", 1.5},
    {44, 2, "Q", "Q", 1},
    {51, 2, "W", "W", 1},
    {52, 2, "E", "E", 1},
    {59, 2, "R", "R", 1},
    {60, 2, "T", "T", 1},
    {67, 2, "Y", "Y", 1},
    {75, 2, "U", "U", 1},
    {76, 2, "I", "I", 1},
    {83, 2, "O", "O", 1},
    {84, 2, "P", "P", 1},
    {91, 2, "[", "[", 1},
    {92, 2, "]", "]", 1},
    {98, 2, "Delete", "Delete", 1},
    {99, 2, "Insert", "Insert", 1},
    {105, 2, "Up", "Up", 1},
    {106, 2, "Clr Home", "Home", 1},
    {114, 2, "Keypad 7", "Keypad 7", 1},
    {115, 2, "Keypad 8", "Keypad 8", 1},
    {122, 2, "Keypad 9", "Keypad 9", 1},
    {123, 2, "Keypad -", "Keypad -", 1},
    {12, 3, "Control", "Left Ctrl", 1.5},
    {45, 3, "A", "A", 1},
    {53, 3, "S", "S", 1},
    {54, 3, "D", "D", 1},
    {61, 3, "F", "F", 1},
    {68, 3, "G", "G", 1},
    {69, 3, "H", "H", 1},
    {77, 3, "J", "J", 1},
    {78, 3, "K", "K", 1},
    {85, 3, "L", "L", 1},
    {93, 3, ";", ";", 1},
    {102, 3, "'", "'", 1},
    {100, 3, "\\", "\\", 1},
    {101, 3, "Return", "Return", 2},
    {107, 3, "Left", "Left", 1},
    {108, 3, "Down", "Down", 1},
    {109, 3, "Right", "Right", 1},
    {116, 3, "Keypad 4", "Keypad 4", 1},
    {117, 3, "Keypad 5", "Keypad 5", 1},
    {124, 3, "Keypad 6", "Keypad 6", 1},
    {125, 3, "Keypad +", "Keypad +", 1},
    {21, 4, "Left Shift", "Left Shift", 2},
    {47, 4, "Z", "Z", 1},
    {55, 4, "X", "X", 1},
    {62, 4, "C", "C", 1},
    {63, 4, "V", "V", 1},
    {70, 4, "B", "B", 1},
    {71, 4, "N", "N", 1},
    {79, 4, "M", "M", 1},
    {86, 4, ",", ",", 1},
    {94, 4, ".", ".", 1},
    {103, 4, "/", "/", 1},
    {39, 4, "Right Shift", "Right Shift", 2},
    {110, 4, "Keypad 1", "Keypad 1", 1},
    {118, 4, "Keypad 2", "Keypad 2", 1},
    {126, 4, "Keypad 3", "Keypad 3", 1},
    {127, 4, "Keypad Enter", "Keypad Enter", 1},
    {30, 5, "Alternate", "Left Alt", 2},
    {87, 5, "Space", "Space", 8},
    {95, 5, "Caps Lock", "Caps Lock", 2},
    {111, 5, "Keypad 0", "Keypad 0", 2},
    {119, 5, "Keypad .", "Keypad .", 1},
};
constexpr int kClock = 1000000;
constexpr int kBitPeriod = 128;
constexpr int kMousePeriod = 1000;
constexpr int kRomBase = 0xf000;
} // namespace

Ikbd::Ikbd(emu::ControllerDefinition& controller, const emu::CoreCreateParams& params)
    : mouse_(params.sync_settings.get_string("port0") == "mouse") {
  const auto bytes = params.firmware("atarist.keyboard");
  if (!bytes || bytes->size() != rom_.size()) {
    throw std::runtime_error("The Atari ST keyboard needs its keyboard.u1 ROM.");
  }
  std::ranges::copy(*bytes, rom_.begin());
  for (const auto& key : kKeys) {
    buttons_[key.contact] = controller.add_button(std::string("Key ") + key.label, "Keyboard");
  }
  int index = 0;
  for (int player : {1, 2}) {
    for (const auto* name : {"Up", "Down", "Left", "Right", "Fire"}) {
      joystick_[index++] = controller.add_button(std::format("P{} {}", player, name), "Joystick");
    }
  }
  left_ = controller.add_button("Mouse Left", "Mouse");
  right_ = controller.add_button("Mouse Right", "Mouse");
  horizontal_ = controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
  vertical_ = controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
}

void Ikbd::reset() {
  matrix_.fill(0xff);
  control_ = 0xff;
  rows_ = 0xffff;
  phase_ = 0;
  serial_ = 0;
  bits_ = 0;
  shift_ = 0;
  cpu_.power_on();
}

std::uint8_t Ikbd::read(std::uint16_t address) { return address >= kRomBase ? rom_[address - kRomBase] : 0xff; }

void Ikbd::update(const emu::InputFrame& input) {
  matrix_.fill(0xff);
  for (const auto& key : kKeys) {
    if (input.pressed(buttons_[key.contact])) {
      matrix_[key.contact / 8] &= static_cast<std::uint8_t>(~(1 << (key.contact & 7)));
    }
  }
  directions_ = 0xff;
  switches_ = 0xff;
  constexpr int kPins[] = {4, 5, 6, 7, 2, 3, 0, 1};
  for (int i = 0; i < 8; ++i) {
    if (input.pressed(joystick_[i < 4 ? i : i + 1])) {
      directions_ &= static_cast<std::uint8_t>(~(1 << kPins[i]));
    }
  }
  if (input.pressed(joystick_[4]) || (mouse_ && input.pressed(right_))) {
    switches_ &= 0xfb;
  }
  if (input.pressed(mouse_ ? left_ : joystick_[9])) {
    switches_ &= 0xfd;
  }
  dx_ = std::clamp(dx_ + input.axis(horizontal_), -255, 255);
  dy_ = std::clamp(dy_ + input.axis(vertical_), -255, 255);
}

std::uint8_t Ikbd::port_in(int port) const {
  if (port == 0) {
    std::uint8_t columns = 0xff;
    for (int row = 1; row < 16; ++row) {
      if ((rows_ & (1 << row)) == 0) {
        columns &= matrix_[row];
      }
    }
    return columns;
  }
  if (port == 1) {
    return bits_ != 0 && (shift_ & 1) == 0 ? switches_ & 0xf7 : switches_;
  }
  if (port == 3 && (control_ & 1) == 0) {
    // P4.0..3 are XB, XA, YA, YB (stkbd.cpp port4_r and mouse_tick).
    constexpr int kPhase[] = {0, 2, 3, 1};
    return mouse_ ? static_cast<std::uint8_t>((directions_ & 0xf0) | kPhase[x_] | (kPhase[y_] << 2)) : directions_;
  }
  return 0xff;
}

void Ikbd::port_out(int port, std::uint8_t value, std::uint8_t direction) {
  value |= ~direction;
  if (port == 1) {
    control_ = value;
  } else if (port == 2) {
    rows_ = (rows_ & 0xff00) | value;
  } else if (port == 3) {
    rows_ = (rows_ & 0xff) | (value << 8);
  }
}

void Ikbd::advance(int cycles, int frequency, devices::Mc6850& acia) {
  phase_ += cycles * kClock;
  while (phase_ >= frequency) {
    const int elapsed = cpu_.step();
    phase_ -= elapsed * frequency;
    movement_ += elapsed;
    if (movement_ >= kMousePeriod) {
      movement_ -= kMousePeriod;
      const int horizontal = std::clamp(dx_, -1, 1);
      const int vertical = std::clamp(dy_, -1, 1);
      x_ = (x_ + horizontal) & 3;
      y_ = (y_ + vertical) & 3;
      dx_ -= horizontal;
      dy_ -= vertical;
    }
    // Mc6850 takes samples at the /16 rate and divides by four internally
    // when TOS selects /64. The SCI sends one start, eight data and one stop.
    serial_ += elapsed;
    if (serial_ >= kBitPeriod / 4) {
      serial_ -= kBitPeriod / 4;
      acia.receive_bit((control_ & 0x10) != 0);
      if (bits_ > 0 && --bits_ % 4 == 0) {
        shift_ >>= 1;
      }
      if (bits_ == 0 && acia.transmit_ready()) {
        shift_ = (acia.transmit() << 1) | 0x200;
        bits_ = 40;
      }
    }
  }
}

std::vector<emu::KeyboardRow> Ikbd::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows(6);
  for (const auto& key : kKeys) {
    const std::string label = key.label;
    rows[key.row].keys.push_back({"Key " + label,
                                  label.starts_with("Keypad ") ? label.substr(7) : label,
                                  {},
                                  key.width,
                                  label.ends_with("Shift")});
  }
  return rows;
}

std::map<std::string, std::string> Ikbd::bindings() {
  std::map<std::string, std::string> result{{"Mouse Left", "Mouse Left"}, {"Mouse Right", "Mouse Right"}};
  for (const auto& key : kKeys) {
    if (key.host[0] != 0) {
      result[std::string("Key ") + key.label] = key.host;
    }
  }
  for (int player : {1, 2}) {
    for (const auto* name : {"Up", "Down", "Left", "Right", "Fire"}) {
      result[std::format("P{} {}", player, name)] =
          std::format("Pad{} {}", player, std::string_view(name) == "Fire" ? "A" : name);
    }
  }
  return result;
}

void Ikbd::sync_state(emu::StateArchive& archive) {
  archive.section("IKBD", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("Clock", phase_);
    archive.sync("Serial", serial_);
    archive.sync("Bits", bits_);
    archive.sync("Shift", shift_);
    archive.sync("Rows", rows_);
    archive.sync("Control", control_);
    archive.sync("MouseClock", movement_);
    archive.sync("X", x_);
    archive.sync("Y", y_);
    archive.sync("DX", dx_);
    archive.sync("DY", dy_);
  });
}
} // namespace vitrine::cores::atarist
