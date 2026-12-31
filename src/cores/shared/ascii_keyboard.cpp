// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/ascii_keyboard.h"

#include <bit>
#include <span>

namespace vitrine::cores {
namespace {

constexpr int kCodesPerLine = 32;

constexpr std::uint8_t kBackspace = 0x08;
constexpr std::uint8_t kTab = 0x09;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kEscape = 0x1B;
constexpr std::uint8_t kRubOut = 0x7F;

[[nodiscard]] bool letter(std::uint8_t code) { return code >= 'A' && code <= 'Z'; }

[[nodiscard]] std::uint8_t shifted(std::uint8_t code) {
  constexpr std::uint8_t kShiftBit = 0x10; // 1 and !, , and <
  if (letter(code) || code == ' ' || code == '0' || code < ' ' || code == kRubOut) {
    return code;
  }
  if (code >= '[' && code <= '^') {
    return static_cast<std::uint8_t>(code | 0x20); // [ and {
  }
  return code == '@' ? static_cast<std::uint8_t>('`') : static_cast<std::uint8_t>(code ^ kShiftBit);
}

} // namespace

std::vector<MatrixRow> AsciiKeyboard::rows(int first_line) {
  const auto key = [&](const char* control, const char* label, const char* shift, int code, const char* host,
                       float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
    return MatrixKey{control, label, shift, "", first_line + code / kCodesPerLine, code % kCodesPerLine,
                     host,    width, look};
  };
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  return {
      {{key("Key Escape", "ESC", "", kEscape, "Escape", 1.0f, kModifier), key("Key 1", "1", "!", '1', "1"),
        key("Key 2", "2", "\"", '2', "2"), key("Key 3", "3", "#", '3', "3"), key("Key 4", "4", "$", '4', "4"),
        key("Key 5", "5", "%", '5', "5"), key("Key 6", "6", "&", '6', "6"), key("Key 7", "7", "'", '7', "7"),
        key("Key 8", "8", "(", '8', "8"), key("Key 9", "9", ")", '9', "9"), key("Key 0", "0", "", '0', "0"),
        key("Key :", ":", "*", ':', "'"), key("Key -", "-", "=", '-', "-"), key("Key ^", "^", "~", '^', "="),
        key("Key Backspace", "BS", "", kBackspace, "Backspace", 1.0f, kModifier)},
       0.0f},
      {{key("Key Tab", "TAB", "", kTab, "Tab", 1.5f, kModifier), key("Key Q", "Q", "", 'Q', "Q"),
        key("Key W", "W", "", 'W', "W"), key("Key E", "E", "", 'E', "E"), key("Key R", "R", "", 'R', "R"),
        key("Key T", "T", "", 'T', "T"), key("Key Y", "Y", "", 'Y', "Y"), key("Key U", "U", "", 'U', "U"),
        key("Key I", "I", "", 'I', "I"), key("Key O", "O", "", 'O', "O"), key("Key P", "P", "", 'P', "P"),
        key("Key @", "@", "`", '@', "`"), key("Key [", "[", "{", '[', "["),
        key("Key Line Feed", "LF", "", kLineFeed, "End", 1.5f, kModifier)},
       0.0f},
      {{MatrixKey{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        key("Key A", "A", "", 'A', "A"), key("Key S", "S", "", 'S', "S"), key("Key D", "D", "", 'D', "D"),
        key("Key F", "F", "", 'F', "F"), key("Key G", "G", "", 'G', "G"), key("Key H", "H", "", 'H', "H"),
        key("Key J", "J", "", 'J', "J"), key("Key K", "K", "", 'K', "K"), key("Key L", "L", "", 'L', "L"),
        key("Key ;", ";", "+", ';', ";"), key("Key ]", "]", "}", ']', "]"),
        key("Key Enter", "RETURN", "", kReturn, "Return", 2.25f, kModifier)},
       0.0f},
      {{MatrixKey{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.25f, kShift},
        key("Key Z", "Z", "", 'Z', "Z"), key("Key X", "X", "", 'X', "X"), key("Key C", "C", "", 'C', "C"),
        key("Key V", "V", "", 'V', "V"), key("Key B", "B", "", 'B', "B"), key("Key N", "N", "", 'N', "N"),
        key("Key M", "M", "", 'M', "M"), key("Key ,", ",", "<", ',', ","), key("Key .", ".", ">", '.', "."),
        key("Key /", "/", "?", '/', "/"), key("Key \\", "\\", "|", '\\', "\\"),
        MatrixKey{"Key Shift", "SHIFT", "", "", -1, 0, "", 1.75f, kShift}},
       0.0f},
      {{key("Key Space", "", "", ' ', "Space", 8.0f),
        key("Key Rub Out", "RUB OUT", "", kRubOut, "Delete", 1.5f, kModifier)},
       3.0f},
  };
}

AsciiKeyboard::AsciiKeyboard(const MatrixKeyboard& keys, int first_line)
    : keys_(keys), first_line_(static_cast<std::size_t>(first_line)), shift_(keys.key_index("Key Shift")),
      control_(keys.key_index("Key Ctrl")) {}

void AsciiKeyboard::sample() {
  constexpr std::uint8_t kControlBits = 0x1F;
  for (std::size_t line = 0; line < held_.size(); ++line) {
    const std::uint32_t down = keys_.line(first_line_ + line);
    const std::uint32_t pressed = down & ~held_[line];
    held_[line] = down;
    if (pressed == 0) {
      continue;
    }
    const auto code =
        static_cast<std::uint8_t>(line * kCodesPerLine + static_cast<std::size_t>(std::countr_zero(pressed)));
    if (keys_.pressed(control_) && code >= '@') {
      code_ = code & kControlBits;
    } else {
      code_ = keys_.pressed(shift_) ? shifted(code) : code;
    }
    ready_ = true;
  }
}

void AsciiKeyboard::reset() {
  ready_ = false;
  code_ = 0;
}

void AsciiKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("ascii_keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("code", code_);
    archive.sync("ready", ready_);
  });
}

} // namespace vitrine::cores
