// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The rows are those of a machine in a photograph (Marcin Wichary, Wikimedia Commons), the places in the matrix those
// of MAME's driver (src/mame/rm/rm480z.cpp, BSD-3-Clause, Robin Sergeant).

#include "cores/rm480z/keyboard.h"

#include <cstddef>
#include <span>

namespace vitrine::cores::rm480z {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kCapsLine = 5;
constexpr std::uint8_t kCapsMask = 0x10;
constexpr std::size_t kShiftLine = 3;
constexpr std::size_t kControlLine = 5;
constexpr std::uint8_t kShiftMask = 0x01; // both

constexpr MatrixKey gap(float width) {
  MatrixKey key;
  key.width = width;
  return key;
}

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{{"Key Esc", "ESC", "", "", 5, 7, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 5, 3, "1"},
        {"Key 2", "2", "\"", "", 5, 6, "2"},
        {"Key 3", "3", "#", "", 1, 3, "3"},
        {"Key 4", "4", "$", "", 1, 6, "4"},
        {"Key 5", "5", "%", "", 2, 3, "5"},
        {"Key 6", "6", "&", "", 2, 6, "6"},
        {"Key 7", "7", "'", "", 4, 3, "7"},
        {"Key 8", "8", "(", "", 4, 6, "8"},
        {"Key 9", "9", ")", "", 0, 3, "9"},
        {"Key 0", "0", "_", "", 0, 6, "0"},
        {"Key -", "-", "=", "", 7, 3, "-"},
        {"Key ^", "^", "~", "", 7, 6, "="},
        {"Key \\", "\\", "|", "", 3, 3, "\\"},
        {"Key Delt", "DELT", "", "", 3, 6, "Backspace, Delete", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", 5, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Q", "Q", "", "", 5, 2, "Q"},
        {"Key W", "W", "", "", 1, 2, "W"},
        {"Key E", "E", "", "", 1, 7, "E"},
        {"Key R", "R", "", "", 2, 2, "R"},
        {"Key T", "T", "", "", 2, 7, "T"},
        {"Key Y", "Y", "", "", 4, 2, "Y"},
        {"Key U", "U", "", "", 4, 7, "U"},
        {"Key I", "I", "", "", 0, 2, "I"},
        {"Key O", "O", "", "", 0, 7, "O"},
        {"Key P", "P", "", "", 7, 2, "P"},
        {"Key @", "@", "`", "", 7, 7, "["},
        {"Key [", "[", "{", "", 3, 2, "]"},
        {"Key Return", "RETURN", "", "", 3, 7, "Return, Keypad Enter", 1.5f, kModifier},
        gap(0.7f),
        {"Key F1", "F1", "", "", 6, 7, "Right Alt+F1", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 6, 3, "Up"},
        {"Key F2", "F2", "", "", 6, 6, "Right Alt+F2", 1.0f, kModifier}},
       0.5f},
      {{{kCapsLock, "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key A", "A", "", "", 5, 5, "A"},
        {"Key S", "S", "", "", 1, 4, "S"},
        {"Key D", "D", "", "", 1, 5, "D"},
        {"Key F", "F", "", "", 2, 4, "F"},
        {"Key G", "G", "", "", 2, 5, "G"},
        {"Key H", "H", "", "", 4, 4, "H"},
        {"Key J", "J", "", "", 4, 5, "J"},
        {"Key K", "K", "", "", 0, 4, "K"},
        {"Key L", "L", "", "", 0, 5, "L"},
        {"Key ;", ";", "+", "", 7, 4, ";"},
        {"Key :", ":", "*", "", 7, 5, "'"},
        {"Key ]", "]", "}", "", 3, 4, "`"},
        {"Key Line Feed", "LINE FEED", "", "", 3, 5, "Right Alt+Return", 1.2f, kModifier},
        gap(0.7f),
        {"Key Left", "←", "", "", 6, 5, "Left", 1.5f},
        {"Key Right", "→", "", "", 6, 2, "Right", 1.5f}},
       0.8f},
      {{{"Key Shift", "SHIFT", "", "", 3, 0, "Left Shift, Right Shift", 1.3f, kShift},
        {"Key Z", "Z", "", "", 5, 1, "Z"},
        {"Key X", "X", "", "", 1, 0, "X"},
        {"Key C", "C", "", "", 1, 1, "C"},
        {"Key V", "V", "", "", 2, 0, "V"},
        {"Key B", "B", "", "", 2, 1, "B"},
        {"Key N", "N", "", "", 4, 1, "N"},
        {"Key M", "M", "", "", 0, 0, "M"},
        {"Key ,", ",", "<", "", 0, 1, ","},
        {"Key .", ".", ">", "", 7, 0, "."},
        {"Key /", "/", "?", "", 7, 1, "/"},
        {"Key Shift", "SHIFT", "", "", 3, 0, "", 1.3f, kShift},
        {"Key Repeat", "REPEAT", "", "", 3, 1, "Right Alt+R", 1.0f, kModifier},
        gap(0.9f),
        {"Key F3", "F3", "", "", 6, 0, "Right Alt+F3", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 6, 1, "Down"},
        {"Key F4", "F4", "", "", 6, 4, "Right Alt+F4", 1.0f, kModifier}},
       1.0f},
      {{{"Key Space", "", "", "", 4, 0, "Space", 8.0f}}, 3.4f},
  };
}

void KeyScanner::sample(const MatrixKeyboard& keys, bool caps_lock) {
  const auto shifts = [](const auto& line) {
    return static_cast<unsigned>((line(kShiftLine) & kShiftMask) | (line(kControlLine) & kShiftMask) << 1);
  };
  const unsigned before = shifts([&](std::size_t line) { return static_cast<unsigned>(down_[line]); });
  const unsigned now = shifts([&](std::size_t line) { return static_cast<unsigned>(keys.line(line)); });
  // The machine works out a shifted character from which key went down first. When both came in one frame, Shift did.
  const bool shift_first = (now & ~before) != 0;
  for (std::size_t line = 0; line < down_.size(); ++line) {
    const auto pressed = static_cast<std::uint8_t>(keys.line(line));
    const std::uint8_t shift = line == kShiftLine || line == kControlLine ? kShiftMask : 0;
    down_[line] = shift_first ? static_cast<std::uint8_t>(pressed & (down_[line] | shift)) : pressed;
  }
  if (caps_lock) {
    down_[kCapsLine] |= kCapsMask;
  }
}

bool KeyScanner::step() {
  if (held_ || waiting_) {
    return false;
  }
  const auto line = static_cast<std::size_t>(place_ >> 3);
  const auto mask = static_cast<std::uint8_t>(1 << (place_ & 7));
  const bool changed = ((down_[line] ^ seen_[line]) & mask) != 0;
  if (changed) {
    code_ = static_cast<std::uint8_t>(place_ | ((down_[line] & mask) != 0 ? 0 : kReleased));
    seen_[line] ^= mask;
    waiting_ = true;
  }
  place_ = (place_ + 1) % kKeys;
  return changed;
}

std::uint8_t KeyScanner::take() {
  waiting_ = false;
  return code_;
}

void KeyScanner::hold(bool on) {
  held_ = on;
  if (on) {
    seen_.fill(0);
  }
}

void KeyScanner::sync_state(emu::StateArchive& archive) {
  archive.section("rm480z_keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("seen", std::span(seen_));
    archive.sync("place", place_);
    archive.sync("code", code_);
    archive.sync("waiting", waiting_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores::rm480z
