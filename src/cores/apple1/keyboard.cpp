// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Apple sold the board without a keyboard and named Datanetics' as one that fits, the maker of the Apple II's: the
// rows and the shifted signs are that keyboard's. SHIFT with K, L and O gives the signs that a teletype has there, as
// the monitor needs a "_" for its rubout; the RUB OUT key gives it alone.

#include "cores/apple1/keyboard.h"

#include <bit>

namespace vitrine::cores::apple1 {
namespace {

constexpr int kCodesPerLine = 16;
constexpr std::uint8_t kEscape = 0x1B;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kControlMask = 0x1F;

// A key's place in the matrix is its code without SHIFT.
MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", code / kCodesPerLine, code % kCodesPerLine, host, width, look};
}
MatrixKey other(const char* control, const char* label, const char* host, float width, std::uint8_t look) {
  return {control, label, "", "", -1, 0, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key('1', "Key 1", "1", "!", "1"), key('2', "Key 2", "2", "\"", "2"), key('3', "Key 3", "3", "#", "3"),
        key('4', "Key 4", "4", "$", "4"), key('5', "Key 5", "5", "%", "5"), key('6', "Key 6", "6", "&", "6"),
        key('7', "Key 7", "7", "'", "7"), key('8', "Key 8", "8", "(", "8"), key('9', "Key 9", "9", ")", "9"),
        key('0', "Key 0", "0", "", "0"), key(':', "Key :", ":", "*", "'"), key('-', "Key -", "-", "=", "-"),
        key('_', "Key Rub Out", "RUB OUT", "", "Backspace", 1.25f, kModifier),
        other("Key Reset", "RESET", "End", 1.25f, kAccent)},
       0.5f},
      {{key(kEscape, "Key Esc", "ESC", "", "Left Alt", 1.0f, kModifier), key('Q', "Key Q", "Q", "", "Q"),
        key('W', "Key W", "W", "", "W"), key('E', "Key E", "E", "", "E"), key('R', "Key R", "R", "", "R"),
        key('T', "Key T", "T", "", "T"), key('Y', "Key Y", "Y", "", "Y"), key('U', "Key U", "U", "", "U"),
        key('I', "Key I", "I", "", "I"), key('O', "Key O", "O", "_", "O"), key('P', "Key P", "P", "@", "P"),
        key(kLineFeed, "Key Line Feed", "LINE FEED", "", "Insert", 1.0f, kModifier),
        key(kReturn, "Key Return", "RETURN", "", "Return", 1.75f, kModifier),
        other("Key Clear Screen", "CLEAR SCREEN", "Home", 1.25f, kAccent)}},
      {{other("Key Ctrl", "CTRL", "Left Ctrl, Right Ctrl", 1.25f, kShift), key('A', "Key A", "A", "", "A"),
        key('S', "Key S", "S", "", "S"), key('D', "Key D", "D", "", "D"), key('F', "Key F", "F", "", "F"),
        key('G', "Key G", "G", "", "G"), key('H', "Key H", "H", "", "H"), key('J', "Key J", "J", "", "J"),
        key('K', "Key K", "K", "[", "K"), key('L', "Key L", "L", "\\", "L"), key(';', "Key ;", ";", "+", ";")}},
      {{other("Key Shift", "SHIFT", "Left Shift, Right Shift", 1.75f, kShift), key('Z', "Key Z", "Z", "", "Z"),
        key('X', "Key X", "X", "", "X"), key('C', "Key C", "C", "", "C"), key('V', "Key V", "V", "", "V"),
        key('B', "Key B", "B", "", "B"), key('N', "Key N", "N", "^", "N"), key('M', "Key M", "M", "]", "M"),
        key(',', "Key ,", ",", "<", ","), key('.', "Key .", ".", ">", "."), key('/', "Key /", "/", "?", "/"),
        other("Key Shift", "SHIFT", "", 1.75f, kShift)}},
      {{gap(2.75f), key(' ', "Key Space", "", "", "Space", 8.0f)}}};
}

// What SHIFT makes of a code. The digits and signs change one bit, as on every keyboard of the time.
std::uint8_t shifted(std::uint8_t code) {
  switch (code) {
  case 'K':
  case 'L':
  case 'M':
  case 'N':
  case 'O':
  case 'P':
    return static_cast<std::uint8_t>(code ^ 0x10);
  case '0':
  case ' ':
  case '_':
    return code;
  default:
    return code > ' ' && code < '@' ? static_cast<std::uint8_t>(code ^ 0x10) : code;
  }
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), shift_(matrix_.key_index("Key Shift")), control_(matrix_.key_index("Key Ctrl")),
      reset_(matrix_.key_index("Key Reset")), clear_(matrix_.key_index("Key Clear Screen")) {}

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  struck_.reset();
  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t down = matrix_.line(line);
    const std::uint32_t fresh = down & ~held_[line];
    held_[line] = down;
    if (fresh == 0) {
      continue;
    }
    auto code = static_cast<std::uint8_t>(line * kCodesPerLine + static_cast<std::size_t>(std::countr_zero(fresh)));
    if (matrix_.pressed(shift_)) {
      code = shifted(code);
    }
    if (matrix_.pressed(control_) && code >= '@') {
      code &= kControlMask;
    }
    struck_ = code;
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) { archive.sync_array("keys_held", std::span(held_)); }

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::apple1
