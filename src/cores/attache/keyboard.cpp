// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/skeleton/attache.cpp (BSD-3-Clause, copyright-holders Barry Rodewald)

#include "cores/attache/keyboard.h"

namespace vitrine::cores::attache {

namespace {

constexpr int kBits = 8;

} // namespace

// The numbers of the keys are the machine's; where the keys stand is partly a guess.
const std::vector<MatrixRow>& Keyboard::rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Esc", "ESC", "", "", 1, 3, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 2, 1, "1"},
        {"Key 2", "2", "@", "", 2, 2, "2"},
        {"Key 3", "3", "#", "", 2, 3, "3"},
        {"Key 4", "4", "$", "", 2, 4, "4"},
        {"Key 5", "5", "%", "", 2, 5, "5"},
        {"Key 6", "6", "&", "", 2, 6, "6"},
        {"Key 7", "7", "*", "", 2, 7, "7"},
        {"Key 8", "8", "(", "", 3, 0, "8"},
        {"Key 9", "9", ")", "", 3, 1, "9"},
        {"Key 0", "0", "^", "", 2, 0, "0"},
        {"Key -", "-", "_", "", 7, 6, "-"},
        {"Key =", "=", "+", "", 3, 5, "="},
        {"Key `", "`", "~", "", 4, 0, "`"},
        {"Key BS", "BS", "", "", 0, 0, "Backspace", 1.0f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", 0, 1, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 6, 1, "Q"},
        {"Key W", "W", "", "", 6, 7, "W"},
        {"Key E", "E", "", "", 4, 5, "E"},
        {"Key R", "R", "", "", 6, 2, "R"},
        {"Key T", "T", "", "", 6, 4, "T"},
        {"Key Y", "Y", "", "", 7, 1, "Y"},
        {"Key U", "U", "", "", 6, 5, "U"},
        {"Key I", "I", "", "", 5, 1, "I"},
        {"Key O", "O", "", "", 5, 7, "O"},
        {"Key P", "P", "", "", 6, 0, "P"},
        {"Key [", "[", "{", "", 7, 3, "["},
        {"Key ]", "]", "}", "", 7, 5, "]"},
        {"Key Del", "DEL", "", "", 7, 7, "Delete", 1.5f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Lock", "LOCK", "", "", 0, 7, "CapsLock", 1.0f, kModifier},
        {"Key A", "A", "", "", 4, 1, "A"},
        {"Key S", "S", "", "", 6, 3, "S"},
        {"Key D", "D", "", "", 4, 4, "D"},
        {"Key F", "F", "", "", 4, 6, "F"},
        {"Key G", "G", "", "", 4, 7, "G"},
        {"Key H", "H", "", "", 5, 0, "H"},
        {"Key J", "J", "", "", 5, 2, "J"},
        {"Key K", "K", "", "", 5, 3, "K"},
        {"Key L", "L", "", "", 5, 4, "L"},
        {"Key ;", ";", ":", "", 3, 3, ";"},
        {"Key '", "'", "\"", "", 3, 2, "'"},
        {"Key Return", "RETURN", "", "", 0, 5, "Return", 2.0f, kModifier}}},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.25f, kShift},
        {"Key Z", "Z", "", "", 7, 2, "Z"},
        {"Key X", "X", "", "", 7, 0, "X"},
        {"Key C", "C", "", "", 4, 3, "C"},
        {"Key V", "V", "", "", 6, 6, "V"},
        {"Key B", "B", "", "", 4, 2, "B"},
        {"Key N", "N", "", "", 5, 6, "N"},
        {"Key M", "M", "", "", 5, 5, "M"},
        {"Key ,", ",", "<", "", 3, 4, ","},
        {"Key .", ".", ">", "", 3, 6, "."},
        {"Key /", "/", "?", "", 3, 7, "/"},
        {"Key \\", "\\", "|", "", 7, 4, "\\"},
        {"Key Line Feed", "LF", "", "", 0, 2, "Insert", 1.75f, kModifier}}},
      {{{"", "", "", "", -1, 0, "", 2.5f},
        {"Key Space", " ", "", "", 1, 0, "Space", 7.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "←", "", "", 1, 4, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 1, 5, "Right", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 1, 6, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 1, 7, "Down", 1.0f, kModifier}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), shift_(keys_.key_index("Key Shift")), control_(keys_.key_index("Key Ctrl")) {}

void Keyboard::reset() {
  held_.fill(0);
  code_ = 0;
  waiting_ = false;
  clock_ = true;
  position_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  constexpr std::uint8_t kControl = 0x40;
  constexpr std::uint8_t kUnshifted = 0x80;
  keys_.sample(input);
  for (std::size_t line = 0; line < held_.size(); ++line) {
    const std::uint32_t down = keys_.line(line);
    held_[line] &= down;
    if (waiting_) {
      continue; // the next key is told of when this one has been read
    }
    for (int contact = 0; contact < 8 && !waiting_; ++contact) {
      const std::uint32_t bit = 1u << contact;
      if ((down & ~held_[line] & bit) != 0) {
        held_[line] |= bit;
        code_ = static_cast<std::uint8_t>(line * 8 + static_cast<std::size_t>(contact)) |
                (keys_.pressed(control_) ? kControl : std::uint8_t{0}) |
                (keys_.pressed(shift_) ? std::uint8_t{0} : kUnshifted);
        waiting_ = true;
        position_ = 0;
      }
    }
  }
}

void Keyboard::set_clock(bool high) {
  if (clock_ && !high && waiting_ && ++position_ > kBits) {
    waiting_ = false;
    position_ = 0;
  }
  clock_ = high;
}

bool Keyboard::line() const { return position_ == 0 ? waiting_ : (code_ >> (position_ - 1) & 1) == 0; }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("code", code_);
    archive.sync("waiting", waiting_);
    archive.sync("clock", clock_);
    archive.sync("position", position_);
  });
}

} // namespace vitrine::cores::attache
