// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The matrix, the legends and the potentiometers' values follow MAME's src/mame/vidbrain/vidbrain.cpp (BSD-3-Clause,
// Curt Coder).

#include "cores/videobrain/controls.h"

namespace vitrine::cores::videobrain {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr std::size_t kColumns = 8;
constexpr std::size_t kNinthColumn = 8;

// SHIFT is a key like any other: the programs make it a switch, on until it is pressed again.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{{"Key Q", "Q", "%", "", 7, 0, "Q"}, {"Key W", "W", "7", "", 6, 0, "W"}, {"Key E", "E", "8", "", 5, 0, "E"},
        {"Key R", "R", "9", "", 4, 0, "R"}, {"Key T", "T", "×", "", 3, 0, "T"}, {"Key Y", "Y", "÷", "", 2, 0, "Y"},
        {"Key U", "U", "!", "", 1, 0, "U"}, {"Key I", "I", "\"", "", 0, 0, "I"}, {"Key O", "O", "#", "", 0, 1, "O"},
        {"Key P", "P", "¢", "", 0, 2, "P"}}},
      {{{"Key A", "A", ".", "", 8, 0, "A"}, {"Key S", "S", "4", "", 7, 1, "S"}, {"Key D", "D", "5", "", 6, 1, "D"},
        {"Key F", "F", "6", "", 5, 1, "F"}, {"Key G", "G", "-", "", 4, 1, "G"}, {"Key H", "H", "/", "", 3, 1, "H"},
        {"Key J", "J", "(", "", 2, 1, "J"}, {"Key K", "K", ")", "", 1, 1, "K"}, {"Key L", "L", "$", "", 1, 2, "L"},
        {"Key ;", ";", "π", "", 0, 3, ";"}},
       0.4f},
      {{{"Key Z", "Z", "1", "", 8, 1, "Z"}, {"Key X", "X", "2", "", 7, 2, "X"}, {"Key C", "C", "3", "", 6, 2, "C"},
        {"Key V", "V", "+", "", 5, 2, "V"}, {"Key B", "B", "=", "", 4, 2, "B"}, {"Key N", "N", ",", "", 3, 2, "N"},
        {"Key M", "M", ":", "", 2, 2, "M"}, {"Key '", "'", "*", "", 1, 3, "'"},
        {"Key Shift", "SHIFT", "", "", 2, 3, "Left Shift, Right Shift", 2.0f, kModifier}},
       0.75f},
      {{{"Key ?", "?", "0", "", 8, 2, "/"},
        {"Key Back", "BACK", "TEXT", "", 8, 3, "PageUp, Left", 1.0f, kModifier},
        {"Key Previous", "PREVIOUS", "COLOR", "", 7, 3, "Home, Up", 1.0f, kModifier},
        {"Key Next", "NEXT", "CLOCK", "", 6, 3, "Return, Right, Down, Keypad Enter", 1.0f, kModifier},
        {"Key Special", "SPECIAL", "ALARM", "", 5, 3, "End", 1.0f, kModifier},
        {"Key Erase", "ERASE", "RESTART", "", 3, 3, "Backspace", 1.0f, kModifier}},
       1.25f},
      {{{"Key Master Control", "MASTER CONTROL", "", "", -1, 0, "Insert", 1.0f, kAccent},
        {"", "", "", "", -1, 0, "", 3.0f},
        {"Key Space", "SPACE", "RUN/STOP", "", 4, 3, "Space", 2.0f, kModifier}}},
  };
}

// The end of a potentiometer that a stick is pushed to. Joystick 4's second one is of a higher value.
constexpr int kSeries = 3900;
constexpr int kStep = 1000;
constexpr std::size_t kLastPot = Controls::kPots - 1;
constexpr int kLastPotEnd = 139;

} // namespace

Controls::Controls(emu::ControllerDefinition& controller) : keyboard_(controller, keyboard_rows()) {
  master_control_key_ = keyboard_.key_index("Key Master Control");
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string number = std::to_string(player + 1);
    const std::string prefix = "P" + number + " ";
    const std::string group = "Joystick " + number;
    Stick& stick = sticks_[player];
    stick.lower = {controller.add_button(prefix + "Left", group), controller.add_button(prefix + "Up", group)};
    stick.upper = {controller.add_button(prefix + "Right", group), controller.add_button(prefix + "Down", group)};
    stick.button = controller.add_button(prefix + "Button", group);
    stick.axes = {controller.add_axis(prefix + "X", {0, kEnd, kCentre}, group),
                  controller.add_axis(prefix + "Y", {0, kEnd, kCentre}, group)};
  }
}

void Controls::sample(const emu::InputFrame& input) {
  keyboard_.sample(input);
  master_control_ = keyboard_.pressed(master_control_key_);
  int buttons = 0;
  for (std::size_t player = 0; player < kPlayers; ++player) {
    Stick& stick = sticks_[player];
    buttons |= input.pressed(stick.button) ? 1 << player : 0;
    for (std::size_t axis = 0; axis < stick.axes.size(); ++axis) {
      const bool lower = input.pressed(stick.lower[axis]);
      const bool upper = input.pressed(stick.upper[axis]);
      stick.position[axis] = lower == upper ? input.axis(stick.axes[axis]) : lower ? 0 : kEnd;
    }
  }
  buttons_ = static_cast<std::uint8_t>(buttons);
}

std::uint8_t Controls::keys(std::uint8_t columns, bool ninth) const {
  std::uint32_t rows = ninth ? keyboard_.line(kNinthColumn) : 0;
  for (std::size_t column = 0; column < kColumns; ++column) {
    if (((columns >> column) & 1) != 0) {
      rows |= keyboard_.line(column);
    }
  }
  return static_cast<std::uint8_t>(rows);
}

int Controls::resistance(std::size_t pot) const {
  const int position = sticks_[pot / 2].position[pot % 2];
  return kSeries + kStep * (pot == kLastPot ? position * kLastPotEnd / kEnd : position);
}

std::map<std::string, std::string> Controls::bindings() {
  auto out = MatrixKeyboard::bindings(keyboard_rows());
  for (std::size_t player = 1; player <= 2; ++player) {
    const std::string number = std::to_string(player);
    for (const char* direction : {"Up", "Down", "Left", "Right"}) {
      out["P" + number + " " + direction] = "Pad" + number + " " + direction + ", Pad" + number + " LStick" + direction;
    }
    out["P" + number + " Button"] = "Pad" + number + " A";
  }
  return out;
}

} // namespace vitrine::cores::videobrain
