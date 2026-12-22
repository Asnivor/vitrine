// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Vas Crabb
// Derived from: MAME src/devices/bus/mackbd/keyboard.cpp and pluskbd.cpp (the matrices and the wiring), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/keyboard.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::mac {
namespace {

// A key off the matrix, on a pin of its own.
constexpr int kShift = 100;
constexpr int kCaps = 101;
constexpr int kOption = 102;
constexpr int kCommand = 103;
constexpr int kNone = -1;

struct Key {
  const char* label;
  const char* alt;   // the shifted legend, if it isn't the letter itself
  const char* host;
  int contact;       // eight times the row, plus the column
  float width;
};
using Row = std::vector<Key>;

const std::vector<Row>& m0110_rows() {
  static const std::vector<Row> kKeys = {
      {{"`", "~", "`", 8 * 8 + 2, 1},
       {"1", "!", "1", 3 * 8 + 0, 1},
       {"2", "@", "2", 3 * 8 + 1, 1},
       {"3", "#", "3", 3 * 8 + 2, 1},
       {"4", "$", "4", 3 * 8 + 3, 1},
       {"5", "%", "5", 3 * 8 + 5, 1},
       {"6", "^", "6", 3 * 8 + 4, 1},
       {"7", "&", "7", 4 * 8 + 2, 1},
       {"8", "*", "8", 4 * 8 + 4, 1},
       {"9", "(", "9", 4 * 8 + 1, 1},
       {"0", ")", "0", 4 * 8 + 5, 1},
       {"-", "_", "-", 4 * 8 + 3, 1},
       {"=", "+", "=", 4 * 8 + 0, 1},
       {"Backspace", "", "Backspace", 8 * 8 + 3, 1.5F}},
      {{"Tab", "", "Tab", 8 * 8 + 0, 1.5F},
       {"Q", "", "Q", 2 * 8 + 0, 1},
       {"W", "", "W", 2 * 8 + 1, 1},
       {"E", "", "E", 2 * 8 + 2, 1},
       {"R", "", "R", 2 * 8 + 3, 1},
       {"T", "", "T", 2 * 8 + 5, 1},
       {"Y", "", "Y", 2 * 8 + 4, 1},
       {"U", "", "U", 5 * 8 + 2, 1},
       {"I", "", "I", 5 * 8 + 4, 1},
       {"O", "", "O", 5 * 8 + 1, 1},
       {"P", "", "P", 5 * 8 + 5, 1},
       {"[", "{", "[", 5 * 8 + 3, 1},
       {"]", "}", "]", 5 * 8 + 0, 1},
       {"\\", "|", "\\", 7 * 8 + 0, 1}},
      {{"Caps Lock", "", "Caps Lock", kCaps, 1.75F},
       {"A", "", "A", 0 * 8 + 0, 1},
       {"S", "", "S", 0 * 8 + 1, 1},
       {"D", "", "D", 0 * 8 + 2, 1},
       {"F", "", "F", 0 * 8 + 3, 1},
       {"G", "", "G", 0 * 8 + 5, 1},
       {"H", "", "H", 0 * 8 + 4, 1},
       {"J", "", "J", 6 * 8 + 2, 1},
       {"K", "", "K", 6 * 8 + 4, 1},
       {"L", "", "L", 6 * 8 + 1, 1},
       {";", ":", ";", 6 * 8 + 5, 1},
       {"'", "\"", "'", 6 * 8 + 3, 1},
       {"Return", "", "Return", 6 * 8 + 0, 1.75F}},
      {{"Shift", "", "Left Shift", kShift, 2.25F},
       {"Z", "", "Z", 1 * 8 + 0, 1},
       {"X", "", "X", 1 * 8 + 1, 1},
       {"C", "", "C", 1 * 8 + 2, 1},
       {"V", "", "V", 1 * 8 + 3, 1},
       {"B", "", "B", 1 * 8 + 5, 1},
       {"N", "", "N", 7 * 8 + 3, 1},
       {"M", "", "M", 7 * 8 + 4, 1},
       {",", "<", ",", 7 * 8 + 1, 1},
       {".", ">", ".", 7 * 8 + 5, 1},
       {"/", "?", "/", 7 * 8 + 2, 1},
       {"Right Shift", "", "Right Shift", kShift, 2.25F}},
      {{"Option", "", "Left Alt", kOption, 1},
       {"Command", "", "Left Ctrl", kCommand, 1.5F},
       {"Space", "", "Space", 8 * 8 + 1, 7},
       {"Enter", "", "Keypad Enter", 8 * 8 + 4, 1.5F},
       {"Right Option", "", "Right Alt", kOption, 1}},
  };
  return kKeys;
}

const std::vector<Row>& m0110a_rows() {
  static const std::vector<Row> kKeys = {
      {{"`", "~", "`", 8 * 8 + 6, 1},
       {"1", "!", "1", 9 * 8 + 6, 1},
       {"2", "@", "2", 0 * 8 + 6, 1},
       {"3", "#", "3", 1 * 8 + 6, 1},
       {"4", "$", "4", 2 * 8 + 6, 1},
       {"5", "%", "5", 3 * 8 + 6, 1},
       {"6", "^", "6", 4 * 8 + 6, 1},
       {"7", "&", "7", 5 * 8 + 6, 1},
       {"8", "*", "8", 6 * 8 + 6, 1},
       {"9", "(", "9", 7 * 8 + 6, 1},
       {"0", ")", "0", 7 * 8 + 1, 1},
       {"-", "_", "-", 0 * 8 + 0, 1},
       {"=", "+", "=", 5 * 8 + 1, 1},
       {"Backspace", "", "Backspace", 4 * 8 + 1, 1.5F},
       {"", "", "", kNone, 0.5F},
       {"Clear", "", "Num Lock", 3 * 8 + 1, 1},
       {"Keypad =", "", "", 2 * 8 + 1, 1},
       {"Keypad /", "", "Keypad /", 1 * 8 + 1, 1},
       {"Keypad *", "", "Keypad *", 0 * 8 + 1, 1}},
      {{"Tab", "", "Tab", 8 * 8 + 5, 1.5F},
       {"Q", "", "Q", 9 * 8 + 5, 1},
       {"W", "", "W", 0 * 8 + 5, 1},
       {"E", "", "E", 1 * 8 + 5, 1},
       {"R", "", "R", 2 * 8 + 5, 1},
       {"T", "", "T", 3 * 8 + 5, 1},
       {"Y", "", "Y", 4 * 8 + 5, 1},
       {"U", "", "U", 5 * 8 + 5, 1},
       {"I", "", "I", 6 * 8 + 5, 1},
       {"O", "", "O", 7 * 8 + 5, 1},
       {"P", "", "P", 0 * 8 + 3, 1},
       {"[", "{", "[", 1 * 8 + 3, 1},
       {"]", "}", "]", 2 * 8 + 3, 1},
       {"", "", "", kNone, 1.5F},
       {"Keypad 7", "", "Keypad 7", 9 * 8 + 2, 1},
       {"Keypad 8", "", "Keypad 8", 0 * 8 + 2, 1},
       {"Keypad 9", "", "Keypad 9", 1 * 8 + 2, 1},
       {"Keypad -", "", "Keypad -", 2 * 8 + 2, 1}},
      {{"Caps Lock", "", "Caps Lock", kCaps, 1.75F},
       {"A", "", "A", 8 * 8 + 4, 1},
       {"S", "", "S", 9 * 8 + 4, 1},
       {"D", "", "D", 0 * 8 + 4, 1},
       {"F", "", "F", 1 * 8 + 4, 1},
       {"G", "", "G", 2 * 8 + 4, 1},
       {"H", "", "H", 3 * 8 + 4, 1},
       {"J", "", "J", 4 * 8 + 4, 1},
       {"K", "", "K", 5 * 8 + 4, 1},
       {"L", "", "L", 6 * 8 + 4, 1},
       {";", ":", ";", 7 * 8 + 4, 1},
       {"'", "\"", "'", 3 * 8 + 3, 1},
       {"Return", "", "Return", 4 * 8 + 3, 1.75F},
       {"", "", "", kNone, 0.5F},
       {"Keypad 4", "", "Keypad 4", 5 * 8 + 3, 1},
       {"Keypad 5", "", "Keypad 5", 6 * 8 + 3, 1},
       {"Keypad 6", "", "Keypad 6", 7 * 8 + 3, 1},
       {"Keypad +", "", "Keypad +", 7 * 8 + 2, 1}},
      {{"Shift", "", "Left Shift", kShift, 2.25F},
       {"Z", "", "Z", 8 * 8 + 1, 1},
       {"X", "", "X", 8 * 8 + 7, 1},
       {"C", "", "C", 9 * 8 + 7, 1},
       {"V", "", "V", 0 * 8 + 7, 1},
       {"B", "", "B", 1 * 8 + 7, 1},
       {"N", "", "N", 2 * 8 + 7, 1},
       {"M", "", "M", 3 * 8 + 7, 1},
       {",", "<", ",", 4 * 8 + 7, 1},
       {".", ">", ".", 5 * 8 + 7, 1},
       {"/", "?", "/", 6 * 8 + 7, 1},
       {"Right Shift", "", "Right Shift", kShift, 1.25F},
       {"Up", "", "Up", 3 * 8 + 2, 1},
       {"", "", "", kNone, 0.5F},
       {"Keypad 1", "", "Keypad 1", 4 * 8 + 2, 1},
       {"Keypad 2", "", "Keypad 2", 5 * 8 + 2, 1},
       {"Keypad 3", "", "Keypad 3", 6 * 8 + 2, 1},
       {"Enter", "", "Keypad Enter", 7 * 8 + 0, 1}},
      {{"Option", "", "Left Alt", kOption, 1.25F},
       {"Command", "", "Left Ctrl", kCommand, 1.75F},
       {"Space", "", "Space", 8 * 8 + 3, 6.5F},
       {"\\", "|", "\\", 1 * 8 + 0, 1},
       {"Left", "", "Left", 2 * 8 + 0, 1},
       {"Right", "", "Right", 3 * 8 + 0, 1},
       {"Down", "", "Down", 4 * 8 + 0, 1},
       {"", "", "", kNone, 0.5F},
       {"Keypad 0", "", "Keypad 0", 5 * 8 + 0, 2},
       {"Keypad .", "", "Keypad .", 6 * 8 + 0, 1}},
  };
  return kKeys;
}

const std::vector<Row>& rows(Keyboard::Model model) {
  return model == Keyboard::Model::kM0110A ? m0110a_rows() : m0110_rows();
}

// The 8021 has a 3 MHz crystal and 30 clocks a machine cycle; the 8048 has 6 MHz and 15.
constexpr int kM0110Cycles = 100000;
constexpr int kM0110ACycles = 400000;
// The M0110's watchdog (two halves of an LM2904): 56 ms without a kick resets the 8021 for 5.6 ms.
constexpr int kWatchdogLimit = 5600;
constexpr int kWatchdogPulse = 560;
constexpr std::size_t kRomSize = 1024;

} // namespace

Keyboard::Keyboard(Model model, emu::ControllerDefinition& controller, const emu::CoreCreateParams& params)
    : model_(model), cpu_(Link{this}, {}, 64) {
  const bool plus = model == Model::kM0110A;
  if (auto bytes = params.firmware ? params.firmware(plus ? "mac.m0110a" : "mac.m0110") : std::nullopt) {
    rom_ = std::move(*bytes);
  }
  if (rom_.size() != kRomSize) {
    throw std::runtime_error(plus ? "The Macintosh Plus keyboard (M0110A) needs the ROM of its 8048."
                                  : "The Macintosh keyboard (M0110) needs the ROM of its 8021.");
  }
  cpu_.set_rom(rom_);
  for (const Row& row : rows(model_)) {
    for (const Key& key : row) {
      buttons_.push_back(key.contact == kNone ? 0 : controller.add_button(std::string("Key ") + key.label, "Keyboard"));
    }
  }
}

void Keyboard::reset_controller() {
  port0_ = 0xff;
  cpu_.reset();
  bus_out(0xff);
}

void Keyboard::power_on() {
  phase_ = 0;
  watchdog_ = 0;
  data_in_ = true;
  std::ranges::fill(cpu_.ram(), std::uint8_t{0});
  reset_controller();
}

void Keyboard::update(const emu::InputFrame& input) {
  matrix_.fill(0);
  shift_ = false;
  caps_ = false;
  option_ = false;
  command_ = false;
  std::size_t index = 0;
  for (const Row& row : rows(model_)) {
    for (const Key& key : row) {
      const std::size_t button = buttons_[index++];
      if (key.contact == kNone || !input.pressed(button)) {
        continue;
      }
      switch (key.contact) {
      case kShift: shift_ = true; break;
      case kCaps: caps_ = true; break;
      case kOption: option_ = true; break;
      case kCommand: command_ = true; break;
      default:
        matrix_[static_cast<std::size_t>(key.contact / 8)] |= static_cast<std::uint8_t>(1 << (key.contact % 8));
        break;
      }
    }
  }
}

// The columns of every row driven low.
std::uint8_t Keyboard::columns() const {
  std::uint8_t pressed = 0;
  if (model_ == Model::kM0110A) {
    const int drive = port1_ | ((port2_ & 3) << 8);
    for (int row = 0; row < kRows; ++row) {
      if ((drive & (1 << row)) == 0) {
        pressed |= matrix_[static_cast<std::size_t>(row)];
      }
    }
    return static_cast<std::uint8_t>(~pressed);
  }
  if ((port2_ & 0x02) == 0) {
    pressed |= matrix_[0];
  }
  for (int row = 1; row < kRows - 1; ++row) {
    if ((port1_ & (1 << (row - 1))) == 0) {
      pressed |= matrix_[static_cast<std::size_t>(row)];
    }
  }
  const int pins = 0xff & ~(pressed & 0x3f) & ~(caps_ ? 0x40 : 0);
  return static_cast<std::uint8_t>(pins & port0_);
}

std::uint8_t Keyboard::port_in(int port) const {
  if (port != 2) {
    return 0xff;
  }
  int pins = 0xff;
  if (model_ == Model::kM0110A) {
    pins &= ~((shift_ ? 0x04 : 0) | (caps_ ? 0x08 : 0) | (option_ ? 0x10 : 0) | (command_ ? 0x20 : 0));
    pins &= data_in_ ? 0xff : ~0x80;
  } else {
    pins &= ~((shift_ ? 0x04 : 0) | (command_ ? 0x08 : 0));
    pins &= data_in_ ? 0xff : ~0x01;
  }
  return static_cast<std::uint8_t>(pins);
}

void Keyboard::port_out(int port, std::uint8_t value) {
  if (port == 1) {
    port1_ = value;
    return;
  }
  if (model_ == Model::kM0110A) {
    clock_out_ = (value & 0x40) != 0;
    data_out_ = (value & 0x80) != 0;
  } else {
    data_out_ = (value & 0x01) != 0;
    if ((port2_ & 0x02) != 0 && (value & 0x02) == 0) {
      watchdog_ = 0;
    }
  }
  port2_ = value;
}

void Keyboard::bus_out(std::uint8_t value) {
  if (model_ == Model::kM0110) {
    port0_ = value;
    clock_out_ = (value & 0x80) != 0;
  }
}

void Keyboard::advance(int clocks, int frequency, bool data) {
  data_in_ = data;
  const int rate = model_ == Model::kM0110A ? kM0110ACycles : kM0110Cycles;
  phase_ += static_cast<std::int64_t>(clocks) * rate;
  while (phase_ >= frequency) {
    int cycles = 1;
    if (watchdog_ < kWatchdogLimit) {
      cycles = cpu_.step();
    }
    phase_ -= static_cast<std::int64_t>(cycles) * frequency;
    if (model_ == Model::kM0110) {
      watchdog_ += cycles;
      if (watchdog_ >= kWatchdogLimit && watchdog_ - cycles < kWatchdogLimit) {
        reset_controller();
        watchdog_ = kWatchdogLimit;
      } else if (watchdog_ >= kWatchdogLimit + kWatchdogPulse) {
        watchdog_ = 0;
      }
    }
  }
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows(model_)) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.contact != kNone) {
        std::string label = key.label;
        cap.control = "Key " + label;
        for (const std::string_view prefix : {"Keypad ", "Right "}) {
          if (label.starts_with(prefix) && label != "Right") {
            label = label.substr(prefix.size());
          }
        }
        cap.label = label == "Command" ? "\xE2\x8C\x98" : label == "Space" ? "" : label;
        cap.alt = key.alt;
        cap.sticky = key.contact >= kShift;
      }
      out.keys.push_back(std::move(cap));
    }
  }
  return layout;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Model model : {Model::kM0110, Model::kM0110A}) {
    for (const Row& row : rows(model)) {
      for (const Key& key : row) {
        if (key.host[0] != 0) {
          result[std::string("Key ") + key.label] = key.host;
        }
      }
    }
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("MacKeyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("Phase", phase_);
    archive.sync("Watchdog", watchdog_);
    archive.sync("Port0", port0_);
    archive.sync("Port1", port1_);
    archive.sync("Port2", port2_);
    archive.sync("ClockOut", clock_out_);
    archive.sync("DataOut", data_out_);
    archive.sync("DataIn", data_in_);
  });
}

} // namespace vitrine::cores::mac
