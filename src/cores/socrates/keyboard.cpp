// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/socrates.cpp (the codes, what the receiver's chip does),
// copyright-holders Jonathan Gevaryahu

#include "cores/socrates/keyboard.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace vitrine::cores::socrates {
namespace {

constexpr auto kAccent = MatrixKey::kAccent;

struct PadButton {
  const char* control;
  const char* host;
};
// The first eight are the bits of a pads' code, the last two those of its upper four.
constexpr std::array<PadButton, 10> kPads = {{{"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                              {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
                                              {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                              {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                              {"P2 Down", "Keypad 2, Pad2 Down, Pad2 LStickDown"},
                                              {"P2 Left", "Keypad 4, Pad2 Left, Pad2 LStickLeft"},
                                              {"P2 Up", "Keypad 8, Pad2 Up, Pad2 LStickUp"},
                                              {"P2 Right", "Keypad 6, Pad2 Right, Pad2 LStickRight"},
                                              {"P1 Button", "Right Ctrl, Pad1 A"},
                                              {"P2 Button", "Keypad Enter, Pad2 A"}}};

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  // The line and the bit are the last two digits of a key's code
  static const std::vector<MatrixRow> kRows = {
      {{{"Key +", "+", "", "", 4, 0, "=, Keypad Plus", 1.0f, kAccent},
        {"Key Minus", "-", "", "", 4, 9, "-, Keypad -", 1.0f, kAccent},
        {"Key Times", "×", "", "", 4, 8, "[, Keypad *", 1.0f, kAccent},
        {"Key Divide", "÷", "", "", 4, 7, "/, Keypad /", 1.0f, kAccent},
        {"Key Erase", "ERASE", "", "", 4, 6, "Backspace", 1.0f, kAccent},
        {"Key Help", "HELP", "", "", 4, 5, "PageDown", 1.0f, kAccent},
        {"Key Answer", "ANSWER", "", "", 4, 4, "PageUp", 1.0f, kAccent},
        {"Key Menu", "MENU", "", "", 4, 3, "Home, Pad1 Back", 1.0f, kAccent},
        {"Key Enter", "ENTER", "", "", 4, 2, "Return, Pad1 Start", 2.0f, kAccent}}},
      {{{"Key 1", "1", "", "", 3, 0, "1"},
        {"Key 2", "2", "", "", 3, 9, "2"},
        {"Key 3", "3", "", "", 3, 8, "3"},
        {"Key 4", "4", "", "", 3, 7, "4"},
        {"Key 5", "5", "", "", 3, 6, "5"},
        {"Key 6", "6", "", "", 3, 5, "6"},
        {"Key 7", "7", "", "", 3, 4, "7"},
        {"Key 8", "8", "", "", 3, 3, "8"},
        {"Key 9", "9", "", "", 3, 2, "9"},
        {"Key 0", "0", "", "", 3, 1, "0"}}},
      {{{"Key A", "A", "", "SO", 2, 0, "A"},
        {"Key B", "B", "", "LA", 2, 9, "B"},
        {"Key C", "C", "", "TI", 2, 8, "C"},
        {"Key D", "D", "", "DO", 2, 7, "D"},
        {"Key E", "E", "", "RE", 2, 6, "E"},
        {"Key F", "F", "", "MI", 2, 5, "F"},
        {"Key G", "G", "", "FA", 2, 4, "G"},
        {"Key H", "H", "", "SO", 2, 3, "H"},
        {"Key I", "I", "", "LA", 2, 2, "I"},
        {"Key Period", ".", "-", "", 2, 1, "."}}},
      {{{"Key J", "J", "", "TI", 1, 0, "J"},
        {"Key K", "K", "", "DO", 1, 9, "K"},
        {"Key L", "L", "", "RE", 1, 8, "L"},
        {"Key M", "M", "", "MI", 1, 7, "M"},
        {"Key N", "N", "", "FA", 1, 6, "N"},
        {"Key O", "O", "", "PAUSE", 1, 5, "O"},
        {"Key P", "P", "", "PLAY", 1, 4, "P"},
        {"Key Q", "Q", "", "NEW", 1, 3, "Q"},
        {"Key R", "R", "", "", 1, 2, "R"},
        {"Key S", "S", "", "", 1, 1, "S"}}},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.0f, MatrixKey::kShift},
        {"Key T", "T", "", "", 0, 9, "T"},
        {"Key U", "U", "", "", 0, 8, "U"},
        {"Key V", "V", "", "", 0, 7, "V"},
        {"Key W", "W", "", "", 0, 6, "W"},
        {"Key X", "X", "", "", 0, 5, "X"},
        {"Key Y", "Y", "", "", 0, 4, "Y"},
        {"Key Z", "Z", "", "", 0, 3, "Z"},
        {"Key Space", "SPACE", "", "", 0, 2, "Space", 2.0f}}}};
  return kRows;
}

std::map<std::string, std::string> keyboard_bindings() {
  auto bindings = MatrixKeyboard::bindings(keyboard_rows());
  for (const PadButton& pad : kPads) {
    bindings[pad.control] = pad.host;
  }
  bindings["Mouse Left"] = "Mouse Left";
  bindings["Mouse Right"] = "Mouse Right";
  return bindings;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, keyboard_rows()), shift_(matrix_.key_index("Key Shift")) {
  for (std::size_t index = 0; index < kPads.size(); ++index) {
    pads_[index] =
        controller.add_button(kPads[index].control, kPads[index].control[1] == '1' ? "Left Pad" : "Right Pad");
  }
  mouse_buttons_ = {controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Right", "Mouse")};
  mouse_axes_ = {controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
                 controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  held_pads_ = 0;
  for (std::size_t index = 0; index < pads_.size(); ++index) {
    held_pads_ = static_cast<std::uint16_t>(held_pads_ | (input.pressed(pads_[index]) ? 1U << index : 0U));
  }
  held_buttons_ = static_cast<std::uint8_t>((input.pressed(mouse_buttons_[0]) ? 2 : 0) |
                                            (input.pressed(mouse_buttons_[1]) ? 1 : 0));
  constexpr std::int32_t kMostKept = 127;
  for (std::size_t axis = 0; axis < moved_.size(); ++axis) {
    moved_[axis] = std::clamp(moved_[axis] + input.axis(mouse_axes_[axis]), -kMostKept, kMostKept);
  }
}

void Keyboard::reset() {
  queue_.fill(0);
  first_ = 0;
  count_ = 0;
}

void Keyboard::power_on() {
  constexpr std::uint16_t kFirstTaken = 0xFF8F; // the console finds something in it at first
  reset();
  taken_ = kFirstTaken;
  asked_ = true;
  last_code_ = 0;
  wait_ = 0;
  last_buttons_ = 0;
  moved_ = {};
}

std::uint16_t Keyboard::code() const {
  if (held_pads_ != 0) {
    return held_pads_;
  }
  constexpr std::uint16_t kKey = 0x400;
  constexpr std::uint16_t kShift = 0x500;
  const unsigned shift = matrix_.pressed(shift_) ? kShift : 0U;
  for (std::size_t line = 0; line < 5; ++line) {
    for (unsigned bit = 0; bit < 10; ++bit) {
      if ((matrix_.line(line) >> bit & 1U) != 0) {
        return static_cast<std::uint16_t>(shift | kKey | line << 4 | bit);
      }
    }
  }
  return static_cast<std::uint16_t>(shift);
}

void Keyboard::queue(std::uint16_t code) {
  if (count_ < queue_.size()) {
    queue_[(first_ + count_) % queue_.size()] = code;
    ++count_;
  }
}

void Keyboard::tick() {
  // A held pad goes on almost at once, a held key after a while
  constexpr std::int32_t kPadWait = 31;
  constexpr std::int32_t kKeyWait = 250;
  constexpr std::int32_t kAgain = 2;
  const std::uint16_t now = code();
  if (now != 0 && now == last_code_) {
    if (--wait_ <= 0) {
      queue(static_cast<std::uint16_t>(kRepeated | now));
      wait_ = kAgain;
    }
  } else if (now != 0) {
    queue(now);
    wait_ = held_pads_ != 0 ? kPadWait : kKeyWait;
  }
  last_code_ = now;

  if (count_ == 0) {
    if (held_buttons_ != last_buttons_) {
      last_buttons_ = held_buttons_;
      constexpr unsigned kButtons = 0x800;
      if (held_buttons_ != 0) {
        queue(static_cast<std::uint16_t>(kButtons | static_cast<unsigned>(held_buttons_) << 8));
      }
    } else if (moved_[0] != 0 || moved_[1] != 0) {
      // Up to seven steps of each; the upper bit is for up and for left
      constexpr unsigned kMoved = 0x800;
      const auto part = [](std::int32_t& moved) {
        constexpr std::int32_t kMost = 7;
        const std::int32_t step = std::clamp(moved, -kMost, kMost);
        moved -= step;
        return static_cast<unsigned>(step < 0 ? 8 - step - 1 : step);
      };
      const unsigned across = part(moved_[0]);
      const unsigned down = part(moved_[1]);
      queue(static_cast<std::uint16_t>(kMoved | down << 4 | across));
    }
  }

  if (asked_ && count_ != 0) {
    asked_ = false;
    std::uint16_t& front = queue_[first_];
    const std::uint16_t code_now = front;
    if ((code_now & kRepeated) != 0) {
      front = 0; // after a repeated one the console wants to hear that nothing is held
    } else {
      first_ = static_cast<std::uint8_t>((first_ + 1) % queue_.size());
      --count_;
    }
    constexpr unsigned kIsOne = 0x80;
    taken_ = static_cast<std::uint16_t>((code_now & 0xFF0U) << 4 | (code_now & 0xFU) | kIsOne);
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("count", count_);
    archive.sync("taken", taken_);
    archive.sync("asked", asked_);
    archive.sync("last_code", last_code_);
    archive.sync("wait", wait_);
    archive.sync("last_buttons", last_buttons_);
    archive.sync_array("moved", std::span(moved_));
  });
  if (archive.is_reading()) {
    first_ %= queue_.size();
    count_ = std::min<std::uint8_t>(count_, static_cast<std::uint8_t>(queue_.size()));
  }
}

} // namespace vitrine::cores::socrates
