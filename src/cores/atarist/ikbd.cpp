// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/atari/stkbd.cpp (key matrix and port wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/ikbd.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores::atarist {
namespace {
struct Key {
  int contact;
  std::uint8_t code; // what the keyboard sends
  int row;
  const char* label;
  const char* host;
  float width;
};

// Contacts are eight times the row-select pin plus the P1 column bit.
constexpr Key kKeys[] = {
    {16, 0x3B, 0, "F1", "F1", 1},
    {24, 0x3C, 0, "F2", "F2", 1},
    {32, 0x3D, 0, "F3", "F3", 1},
    {40, 0x3E, 0, "F4", "F4", 1},
    {48, 0x3F, 0, "F5", "F5", 1},
    {56, 0x40, 0, "F6", "F6", 1},
    {64, 0x41, 0, "F7", "F7", 1},
    {72, 0x42, 0, "F8", "F8", 1},
    {80, 0x43, 0, "F9", "F9", 1},
    {88, 0x44, 0, "F10", "F10", 1},
    {41, 0x01, 1, "Esc", "Esc", 1},
    {42, 0x02, 1, "1", "1", 1},
    {49, 0x03, 1, "2", "2", 1},
    {50, 0x04, 1, "3", "3", 1},
    {57, 0x05, 1, "4", "4", 1},
    {58, 0x06, 1, "5", "5", 1},
    {65, 0x07, 1, "6", "6", 1},
    {66, 0x08, 1, "7", "7", 1},
    {73, 0x09, 1, "8", "8", 1},
    {74, 0x0A, 1, "9", "9", 1},
    {81, 0x0B, 1, "0", "0", 1},
    {82, 0x0C, 1, "-", "-", 1},
    {89, 0x0D, 1, "=", "=", 1},
    {90, 0x29, 1, "`", "`", 1},
    {97, 0x0E, 1, "Backspace", "Backspace", 2},
    {96, 0x62, 1, "Help", "PageUp", 1},
    {104, 0x61, 1, "Undo", "PageDown", 1},
    {112, 0x63, 1, "Keypad (", "End", 1},
    {113, 0x64, 1, "Keypad )", "PrintScreen", 1},
    {120, 0x65, 1, "Keypad /", "Keypad /", 1},
    {121, 0x66, 1, "Keypad *", "Keypad *", 1},
    {43, 0x0F, 2, "Tab", "Tab", 1.5},
    {44, 0x10, 2, "Q", "Q", 1},
    {51, 0x11, 2, "W", "W", 1},
    {52, 0x12, 2, "E", "E", 1},
    {59, 0x13, 2, "R", "R", 1},
    {60, 0x14, 2, "T", "T", 1},
    {67, 0x15, 2, "Y", "Y", 1},
    {75, 0x16, 2, "U", "U", 1},
    {76, 0x17, 2, "I", "I", 1},
    {83, 0x18, 2, "O", "O", 1},
    {84, 0x19, 2, "P", "P", 1},
    {91, 0x1A, 2, "[", "[", 1},
    {92, 0x1B, 2, "]", "]", 1},
    {98, 0x53, 2, "Delete", "Delete", 1},
    {99, 0x52, 2, "Insert", "Insert", 1},
    {105, 0x48, 2, "Up", "Up", 1},
    {106, 0x47, 2, "Clr Home", "Home", 1},
    {114, 0x67, 2, "Keypad 7", "Keypad 7", 1},
    {115, 0x68, 2, "Keypad 8", "Keypad 8", 1},
    {122, 0x69, 2, "Keypad 9", "Keypad 9", 1},
    {123, 0x4A, 2, "Keypad -", "Keypad -", 1},
    {12, 0x1D, 3, "Control", "Left Ctrl", 1.5},
    {45, 0x1E, 3, "A", "A", 1},
    {53, 0x1F, 3, "S", "S", 1},
    {54, 0x20, 3, "D", "D", 1},
    {61, 0x21, 3, "F", "F", 1},
    {68, 0x22, 3, "G", "G", 1},
    {69, 0x23, 3, "H", "H", 1},
    {77, 0x24, 3, "J", "J", 1},
    {78, 0x25, 3, "K", "K", 1},
    {85, 0x26, 3, "L", "L", 1},
    {93, 0x27, 3, ";", ";", 1},
    {102, 0x28, 3, "'", "'", 1},
    {100, 0x2B, 3, "\\", "\\", 1},
    {101, 0x1C, 3, "Return", "Return", 2},
    {107, 0x4B, 3, "Left", "Left", 1},
    {108, 0x50, 3, "Down", "Down", 1},
    {109, 0x4D, 3, "Right", "Right", 1},
    {116, 0x6A, 3, "Keypad 4", "Keypad 4", 1},
    {117, 0x6B, 3, "Keypad 5", "Keypad 5", 1},
    {124, 0x6C, 3, "Keypad 6", "Keypad 6", 1},
    {125, 0x4E, 3, "Keypad +", "Keypad +", 1},
    {21, 0x2A, 4, "Left Shift", "Left Shift", 2},
    {47, 0x2C, 4, "Z", "Z", 1},
    {55, 0x2D, 4, "X", "X", 1},
    {62, 0x2E, 4, "C", "C", 1},
    {63, 0x2F, 4, "V", "V", 1},
    {70, 0x30, 4, "B", "B", 1},
    {71, 0x31, 4, "N", "N", 1},
    {79, 0x32, 4, "M", "M", 1},
    {86, 0x33, 4, ",", ",", 1},
    {94, 0x34, 4, ".", ".", 1},
    {103, 0x35, 4, "/", "/", 1},
    {39, 0x36, 4, "Right Shift", "Right Shift", 2},
    {110, 0x6D, 4, "Keypad 1", "Keypad 1", 1},
    {118, 0x6E, 4, "Keypad 2", "Keypad 2", 1},
    {126, 0x6F, 4, "Keypad 3", "Keypad 3", 1},
    {127, 0x72, 4, "Keypad Enter", "Keypad Enter", 1},
    {30, 0x38, 5, "Alternate", "Left Alt", 2},
    {87, 0x39, 5, "Space", "Space", 8},
    {95, 0x3A, 5, "Caps Lock", "Caps Lock", 2},
    {111, 0x70, 5, "Keypad 0", "Keypad 0", 2},
    {119, 0x71, 5, "Keypad .", "Keypad .", 1},
};
constexpr int kClock = 1000000;
constexpr int kBitPeriod = 128;
constexpr int kMousePeriod = 1000;
constexpr int kRomBase = 0xf000;
} // namespace

Ikbd::Ikbd(emu::ControllerDefinition& controller, const emu::CoreCreateParams& params)
    : mouse_(params.sync_settings.get_string("port0") == "mouse") {
  const auto& processor = params.sync_settings.get_string("keyboard");
  if (processor != "protocol") {
    const auto bytes = params.firmware ? params.firmware("atarist.keyboard") : std::nullopt;
    if (bytes && bytes->size() == rom_.size()) {
      std::ranges::copy(*bytes, rom_.begin());
      use_rom_ = true;
    } else if (processor == "rom") {
      throw std::runtime_error("The Atari ST keyboard's ROM, keyboard.u1, isn't here.");
    } else if (params.message) {
      params.message("The keyboard's ROM, keyboard.u1, isn't here: Vitrine's own keyboard stands in for it.");
    }
  }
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
  protocol_.reset();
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

std::uint8_t Ikbd::direction_pins() const {
  // P4.0..3 are XB, XA, YA, YB (stkbd.cpp port4_r and mouse_tick).
  constexpr int kPhase[] = {0, 2, 3, 1};
  return mouse_ ? static_cast<std::uint8_t>((directions_ & 0xf0) | kPhase[x_] | (kPhase[y_] << 2)) : directions_;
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
    return direction_pins();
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
  if (!use_rom_) {
    advance_protocol(cycles, frequency, acia);
    return;
  }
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

// The same line and the same looks at the keys without the processor: a bit takes 128 microseconds.
void Ikbd::advance_protocol(int cycles, int frequency, devices::Mc6850& acia) {
  constexpr int kStep = kBitPeriod / 4;
  constexpr int kFrame = 40; // steps: a start bit, eight of data and a stop bit
  phase_ += cycles * (kClock / kStep);
  while (phase_ >= frequency) {
    phase_ -= frequency;
    movement_ += kStep;
    if (movement_ >= kMousePeriod) {
      movement_ -= kMousePeriod;
      poll_protocol();
    }
    if (sent_bits_ == 0) {
      if (const int byte = protocol_.next_byte(); byte >= 0) {
        sent_ = byte << 1 | 0x200;
        sent_bits_ = kFrame;
      }
    }
    acia.receive_bit(sent_bits_ == 0 || (sent_ & 1) != 0);
    if (sent_bits_ > 0 && --sent_bits_ % 4 == 0) {
      sent_ >>= 1;
    }
    if (bits_ > 0 && --bits_ == 0) {
      protocol_.receive(static_cast<std::uint8_t>(shift_));
    }
    if (bits_ == 0 && acia.transmit_ready()) {
      shift_ = acia.transmit();
      bits_ = kFrame;
    }
  }
}

void Ikbd::poll_protocol() {
  IkbdProtocol::Inputs now;
  for (const auto& key : kKeys) {
    now.keys[key.code] = (matrix_[key.contact / 8] & 1 << (key.contact & 7)) == 0;
  }
  const auto low = [](std::uint8_t pins, int pin) { return (pins & 1 << pin) == 0; };
  const auto directions = direction_pins(); // the mouse's own, taken for a joystick, are as odd as on the ST
  constexpr std::array<std::array<int, 4>, 2> kPins{{{0, 1, 2, 3}, {4, 5, 6, 7}}}; // up, down, left, right
  for (std::size_t port = 0; port < 2; ++port) {
    for (std::size_t way = 0; way < 4; ++way) {
      now.joystick[port] |= static_cast<std::uint8_t>(low(directions, kPins[port][way]) ? 1 << way : 0);
    }
  }
  // the fire buttons are the mouse's: the left one port 0's
  now.left = low(switches_, 1);
  now.right = low(switches_, 2);
  now.joystick[0] |= now.left ? 0x80 : 0;
  now.joystick[1] |= now.right ? 0x80 : 0;
  if (mouse_) {
    now.dx = std::clamp(dx_, -1, 1);
    now.dy = std::clamp(dy_, -1, 1);
    x_ = (x_ + now.dx) & 3;
    y_ = (y_ + now.dy) & 3;
  }
  dx_ -= std::clamp(dx_, -1, 1);
  dy_ -= std::clamp(dy_, -1, 1);
  protocol_.poll(now);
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
  for (int player : {1, 2, 3, 4}) {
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
    if (!use_rom_) {
      archive.sync("Sent", sent_);
      archive.sync("SentBits", sent_bits_);
      protocol_.sync_state(archive);
    }
  });
}
} // namespace vitrine::cores::atarist
