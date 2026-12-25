// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keypad's columns and what BASIC's overlay prints beside its keys follow MAME's src/mame/bally/astrohome.cpp
// (BSD-3-Clause, Nicola Salmoria, Mike Coates, Frank Palazzolo, Aaron Giles, Dirk Best).

#include "cores/astrocade/controls.h"

#include <algorithm>

namespace vitrine::cores::astrocade {
namespace {

constexpr int kLeftColumn = 3;
constexpr std::int32_t kTurnPerFrame = 4;
constexpr std::int32_t kRightStop = 255;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

// `basic`: what the key types with BASIC's overlay on, alone; `coloured`: after the green, red and blue keys.
MatrixKey key(int column, int row, const char* control, const char* label, const char* basic, const char* coloured,
              const char* host, std::uint8_t look = kPlain) {
  return {control, label, basic, coloured, kLeftColumn - column, row, host, 1.0f, look};
}

std::vector<MatrixRow> keypad_rows() {
  return {
      {{key(0, 0, "Key C", "C", "GO", "", "Return, Keypad Enter", kModifier),
        key(1, 0, "Key Up", "↑", "PAUSE", "/ \\", "PageUp", kModifier),
        key(2, 0, "Key Down", "↓", "HALT", "", "PageDown", kModifier),
        key(3, 0, "Key %", "%", "÷", "[ ]", "\\", kModifier)}},
      {{key(0, 1, "Key MR", "MR", "7", "A B C", "R", kModifier),
        key(1, 1, "Key MS", "MS", "8", "D E F", "S", kModifier),
        key(2, 1, "Key CH", "CH", "9", "G H I", "H", kModifier),
        key(3, 1, "Key /", "÷", "×", "J K L", "/, Keypad /", kModifier)}},
      {{key(0, 2, "Key 7", "7", "4", "M N O", "7"), key(1, 2, "Key 8", "8", "5", "P Q R", "8"),
        key(2, 2, "Key 9", "9", "6", "S T U", "9"),
        key(3, 2, "Key *", "×", "-", "V W X", "Keypad *, X", kModifier)}},
      {{key(0, 3, "Key 4", "4", "1", "Y Z !", "4"), key(1, 3, "Key 5", "5", "2", "← ' →", "5"),
        key(2, 3, "Key 6", "6", "3", "↑ . ↓", "6"), key(3, 3, "Key -", "-", "+", "& @ *", "-, Keypad -", kModifier)}},
      {{key(0, 4, "Key 1", "1", "SPACE", "$ , ?", "1"), key(1, 4, "Key 2", "2", "0", "< \" >", "2"),
        key(2, 4, "Key 3", "3", "ERASE", "( ; )", "3"),
        key(3, 4, "Key +", "+", "=", "# % :", "Keypad +", kModifier)}},
      {{key(0, 5, "Key CE", "CE", "GREEN", "", "E", kModifier), key(1, 5, "Key 0", "0", "RED", "", "0"),
        key(2, 5, "Key .", ".", "BLUE", "", "., Keypad ."), key(3, 5, "Key =", "=", "WORDS", "", "=", kAccent)}},
  };
}

std::string control(std::size_t player, const char* name) { return "P" + std::to_string(player + 1) + " " + name; }

} // namespace

Controls::Controls(emu::ControllerDefinition& controller) : keypad_(controller, keypad_rows()) {
  constexpr std::array<const char*, kContacts> kNames = {"Up", "Down", "Left", "Right", "Trigger"};
  for (std::size_t player = 0; player < kPlayers; ++player) {
    Hand& hand = hands_[player];
    const std::string group = "Hand control " + std::to_string(player + 1);
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      hand.buttons[contact] = controller.add_button(control(player, kNames[contact]), group);
    }
    hand.turn_left = controller.add_button(control(player, "Knob Left"), group);
    hand.turn_right = controller.add_button(control(player, "Knob Right"), group);
    hand.axis = controller.add_axis(control(player, "Knob"), {0, kRightStop, kCentre}, group);
  }
}

void Controls::sample(const emu::InputFrame& input) {
  keypad_.sample(input);
  for (Hand& hand : hands_) {
    int contacts = 0;
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      contacts |= input.pressed(hand.buttons[contact]) ? 1 << contact : 0;
    }
    hand.contacts = static_cast<std::uint8_t>(contacts);
    const std::int32_t axis = input.axis(hand.axis);
    if (axis != hand.axis_at) {
      hand.axis_at = axis;
      hand.position = axis;
    }
    hand.position += input.pressed(hand.turn_right) ? kTurnPerFrame : 0;
    hand.position -= input.pressed(hand.turn_left) ? kTurnPerFrame : 0;
    hand.position = std::clamp(hand.position, std::int32_t{0}, kRightStop);
  }
}

std::map<std::string, std::string> Controls::bindings() {
  auto out = MatrixKeyboard::bindings(keypad_rows());
  out["P1 Up"] = "Up, Pad1 Up, Pad1 LStickUp";
  out["P1 Down"] = "Down, Pad1 Down, Pad1 LStickDown";
  out["P1 Left"] = "Left, Pad1 Left, Pad1 LStickLeft";
  out["P1 Right"] = "Right, Pad1 Right, Pad1 LStickRight";
  out["P1 Trigger"] = "Space, Pad1 A";
  out["P1 Knob Left"] = "Z, Pad1 RStickLeft";
  out["P1 Knob Right"] = "C, Pad1 RStickRight";
  out["P2 Up"] = "Pad2 Up, Pad2 LStickUp";
  out["P2 Down"] = "Pad2 Down, Pad2 LStickDown";
  out["P2 Left"] = "Pad2 Left, Pad2 LStickLeft";
  out["P2 Right"] = "Pad2 Right, Pad2 LStickRight";
  out["P2 Trigger"] = "Pad2 A";
  out["P2 Knob Left"] = "Pad2 RStickLeft";
  out["P2 Knob Right"] = "Pad2 RStickRight";
  return out;
}

void Controls::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_controls", 1, [&] {
    for (Hand& hand : hands_) {
      archive.sync("position", hand.position);
      archive.sync("axis_at", hand.axis_at);
    }
  });
}

} // namespace vitrine::cores::astrocade
