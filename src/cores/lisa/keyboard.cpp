// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lisa/keyboard.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::lisa {
namespace {

constexpr int kNone = -1;

struct Key {
  const char* label;
  const char* alt;
  const char* host;
  int contact;  // the column times eight, and the row (the order of the ROM's table at 0x300)
  float width;
  bool sticky = false;
};
using Row = std::vector<Key>;

const std::vector<Row>& rows() {
  static const std::vector<Row> kRows = {
      {{"`", "~", "`", 5, 1},
       {"1", "!", "1", 4, 1},
       {"2", "@", "2", 77, 1},
       {"3", "#", "3", 76, 1},
       {"4", "$", "4", 45, 1},
       {"5", "%", "5", 44, 1},
       {"6", "^", "6", 53, 1},
       {"7", "&", "7", 52, 1},
       {"8", "*", "8", 61, 1},
       {"9", "(", "9", 60, 1},
       {"0", ")", "0", 21, 1},
       {"-", "_", "-", 20, 1},
       {"=", "+", "=", 13, 1},
       {"Backspace", "", "Backspace", 12, 1.5F},
       {"", "", "", kNone, 0.75F},
       {"Clear", "", "Delete", 93, 1},
       {"Keypad -", "", "Keypad -", 92, 1},
       {"Keypad +", "", "Keypad +", 82, 1},
       {"Keypad *", "", "Keypad *", 85, 1}},
      {{"Tab", "", "Tab", 6, 1.5F},
       {"Q", "", "Q", 7, 1},
       {"W", "", "W", 78, 1},
       {"E", "", "E", 79, 1},
       {"R", "", "R", 46, 1},
       {"T", "", "T", 47, 1},
       {"Y", "", "Y", 54, 1},
       {"U", "", "U", 55, 1},
       {"I", "", "I", 62, 1},
       {"O", "", "O", 63, 1},
       {"P", "", "P", 22, 1},
       {"[", "{", "[", 23, 1},
       {"]", "}", "]", 14, 1},
       {"\\", "|", "\\", 15, 1},
       {"", "", "", kNone, 0.75F},
       {"Keypad 7", "", "Keypad 7", 94, 1},
       {"Keypad 8", "", "Keypad 8", 95, 1},
       {"Keypad 9", "", "Keypad 9", 86, 1},
       {"Keypad /", "", "Keypad /", 87, 1}},
      {{"Caps Lock", "", "CapsLock", 3, 1.75F, true},
       {"A", "", "A", 2, 1},
       {"S", "", "S", 75, 1},
       {"D", "", "D", 74, 1},
       {"F", "", "F", 43, 1},
       {"G", "", "G", 42, 1},
       {"H", "", "H", 51, 1},
       {"J", "", "J", 50, 1},
       {"K", "", "K", 59, 1},
       {"L", "", "L", 58, 1},
       {";", ":", ";", 19, 1},
       {"'", "\"", "'", 18, 1},
       {"Return", "", "Return", 11, 1.75F},
       {"", "", "", kNone, 0.75F},
       {"Keypad 4", "", "Keypad 4", 91, 1},
       {"Keypad 5", "", "Keypad 5", 90, 1},
       {"Keypad 6", "", "Keypad 6", 83, 1},
       {"Keypad ,", "", "Page Down", 84, 1}},
      {{"Shift", "", "Left Shift", 1, 2.25F, true},
       {"Z", "", "Z", 0, 1},
       {"X", "", "X", 73, 1},
       {"C", "", "C", 72, 1},
       {"V", "", "V", 41, 1},
       {"B", "", "B", 40, 1},
       {"N", "", "N", 49, 1},
       {"M", "", "M", 48, 1},
       {",", "<", ",", 57, 1},
       {".", ">", ".", 56, 1},
       {"/", "?", "/", 17, 1},
       {"Right Shift", "", "Right Shift", 8, 2.25F, true},
       {"", "", "", kNone, 0.75F},
       {"Keypad 1", "", "Keypad 1", 89, 1},
       {"Keypad 2", "", "Keypad 2", 88, 1},
       {"Keypad 3", "", "Keypad 3", 81, 1},
       {"Keypad Enter", "", "Keypad Enter", 80, 1}},
      {{"", "", "", kNone, 1.25F},
       {"Option", "", "Left Alt", 69, 1.25F, true},
       {"Command", "", "Left Ctrl", 68, 1.25F, true},
       {"Space", "", "Space", 70, 7.0F},
       {"Enter", "", "Right Ctrl", 71, 1.25F},
       {"Right Option", "", "Right Alt", 67, 1.25F, true},
       {"", "", "", kNone, 2.0F},
       {"Keypad 0", "", "Keypad 0", 66, 2.0F},
       {"Keypad .", "", "Keypad .", 65, 1}},
  };
  return kRows;
}

constexpr std::size_t kRomSize = 1024;
constexpr int kRamBytes = 128;
constexpr std::uint64_t kCycleRate = 400'000;  // a 6 MHz crystal, and fifteen clocks a machine cycle
// The computer resets the keyboard by holding its line low, which a resistor and a capacitor here turn into a reset.
constexpr int kResetCycles = 2000;  // 5 ms

constexpr std::uint8_t kLineBit = 0x80;  // of port 2: its own hold on the line
constexpr std::uint8_t kIdPins = 0x40 | kLineBit;

} // namespace

Keyboard::Keyboard(int clock, emu::ControllerDefinition& controller, const emu::CoreCreateParams& params)
    : clock_(static_cast<std::uint64_t>(clock)), cpu_(Link{this}, {}, kRamBytes) {
  if (auto bytes = params.firmware ? params.firmware("lisa.keyboard") : std::nullopt) {
    rom_ = std::move(*bytes);
  }
  if (rom_.size() != kRomSize) {
    throw std::runtime_error("The Lisa needs the ROM of its keyboard's 8049.");
  }
  cpu_.set_rom(rom_);
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      buttons_.push_back(key.contact == kNone ? 0 : controller.add_button(std::string("Key ") + key.label, "Keyboard"));
    }
  }
}

void Keyboard::power_on(std::uint64_t now) {
  start_ = now;
  cycles_ = 0;
  low_cycles_ = 0;
  held_ = false;
  column_ = 0;
  computer_low_ = false;
  reached_ = 0;
  computer_changed_ = 0;
  std::ranges::fill(cpu_.ram(), std::uint8_t{0});
  cpu_.reset();
  keyboard_low_ = false;
  next_keyboard_low_ = false;
}

void Keyboard::update(const emu::InputFrame& input) {
  matrix_.fill(0);
  std::size_t index = 0;
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      const std::size_t button = buttons_[index];
      ++index;
      if (key.contact != kNone && input.pressed(button)) {
        matrix_[static_cast<std::size_t>(key.contact / 8)] |= static_cast<std::uint8_t>(1 << (key.contact % 8));
      }
    }
  }
}

void Keyboard::set_computer_low(bool low) {
  if (low != computer_low_) {
    computer_low_ = low;
    computer_changed_ = reached_;
  }
}

bool Keyboard::line_was_low() const {
  const bool by_computer = cycles_ > computer_changed_ ? computer_low_ : !computer_low_;
  return by_computer || keyboard_low_;
}

// The COP421 asks for a byte with a pulse of eight cycles. The program answers it in an interrupt, where a JNI that
// still finds the line low takes it for a reset and stops. It depends on when the 8049 looks at the pin: for the
// interrupt as an instruction's last cycle starts, for the JNI in its second cycle.
void Keyboard::run_to(std::uint64_t now) {
  const std::uint64_t target = (now - start_) * kCycleRate / clock_;
  reached_ = target;
  while (cycles_ + 1 < target) {
    // The bits are six or seven cycles long and the COP421 reads each near its end, so that it matters that an
    // instruction changes its port in its last cycle.
    keyboard_low_ = next_keyboard_low_;
    int cycles = 1;
    if (!held_) {
      cycles = cpu_.step();
    } else if (!line_low()) {
      held_ = false;
      cpu_.reset();
    }
    cycles_ += static_cast<std::uint64_t>(cycles);
    if (!line_low()) {
      low_cycles_ = 0;
    } else if (!held_) {
      low_cycles_ += cycles;
      if (low_cycles_ >= kResetCycles) {
        held_ = true;
        keyboard_low_ = false;  // its ports go high
        next_keyboard_low_ = false;
      }
    }
  }
  if (cycles_ < target) {
    keyboard_low_ = next_keyboard_low_;
  }
}

std::uint8_t Keyboard::port_in(int port) const {
  if (port == 1) {
    return static_cast<std::uint8_t>(~matrix_[column_ % kColumns]);
  }
  return kUnitedStates | kIdPins;
}

void Keyboard::port_out(int port, std::uint8_t value) {
  if (port == 2) {
    next_keyboard_low_ = (value & kLineBit) == 0;
  } else if (value != 0xff) {
    // it puts a column's number out for the matrix's driver to latch, then lets the port go to read the rows
    column_ = value;
  }
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows()) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.contact != kNone) {
        std::string label = key.label;
        cap.control = "Key " + label;
        for (const std::string_view prefix : {"Keypad ", "Right "}) {
          if (label.starts_with(prefix)) {
            label = label.substr(prefix.size());
          }
        }
        cap.label = label == "Command" ? "Apple" : label == "Space" ? "" : label;
        cap.alt = key.alt;
        cap.sticky = key.sticky;
      }
      out.keys.push_back(std::move(cap));
    }
  }
  return layout;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.host[0] != 0) {
        result[std::string("Key ") + key.label] = key.host;
      }
    }
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("LisaKeyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync_array("Matrix", std::span(matrix_));
    archive.sync("Start", start_);
    archive.sync("Cycles", cycles_);
    archive.sync("LowCycles", low_cycles_);
    archive.sync("Held", held_);
    archive.sync("Column", column_);
    archive.sync("KeyboardLow", keyboard_low_);
    archive.sync("NextKeyboardLow", next_keyboard_low_);
    archive.sync("ComputerLow", computer_low_);
    archive.sync("Reached", reached_);
    archive.sync("ComputerChanged", computer_changed_);
  });
}

} // namespace vitrine::cores::lisa
