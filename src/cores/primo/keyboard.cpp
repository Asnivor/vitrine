// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The addresses are the hardware description's (Primo füzetek, part 5.3.2.3) and, for the B series, those of the
// manufacturer's drawing of the "Primo '84.2" keyboard. The A series' rows are its plate's. The C-64 is given the B
// series' rows with the signs its ROM types, which are the plate's: no picture of its keys has been found.

#include "cores/primo/keyboard.h"

#include <cstddef>

namespace vitrine::cores::primo {
namespace {

constexpr int kKeysPerLine = 16;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int address, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", address / kKeysPerLine, address % kKeysPerLine, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> touch_plate_rows() {
  return {
      {{key(0x01, "Key Up", "↑", "", "Up"), key(0x0D, "Key 1", "1", "!", "1"), key(0x0B, "Key 2", "2", "\"", "2"),
        key(0x09, "Key 3", "3", "#", "3"), key(0x1F, "Key 4", "4", "$", "4"), key(0x1D, "Key 5", "5", "%", "5"),
        key(0x1B, "Key 6", "6", "&", "6"), key(0x17, "Key 7", "7", "/", "7"), key(0x21, "Key 8", "8", "(", "8"),
        key(0x2D, "Key 9", "9", ")", "9"), key(0x25, "Key 0", "0", "=", "0"), key(0x23, "Key +", "+", "?", "="),
        key(0x30, "Key Ü", "Ü", "", "]"), key(0x39, "Key Left", "←", "", "Left, Backspace"),
        key(0x3F, "Key Brk", "BRK", "", "End", 1.0f, kModifier)},
       0.5f},
      {{key(0x07, "Key Ctr", "CTR", "", "Left Ctrl, Right Ctrl", 1.0f, kShift), key(0x0F, "Key Down", "↓", "", "Down"),
        key(0x0C, "Key Q", "Q", "", "Q"), key(0x06, "Key W", "W", "", "W"), key(0x04, "Key E", "E", "", "E"),
        key(0x14, "Key R", "R", "", "R"), key(0x16, "Key T", "T", "", "T"), key(0x22, "Key Z", "Z", "", "Z"),
        key(0x24, "Key U", "U", "", "U"), key(0x2E, "Key I", "I", "", "I"), key(0x34, "Key O", "O", "", "O"),
        key(0x32, "Key P", "P", "", "P"), key(0x3E, "Key Ö", "Ö", "", "["), key(0x3D, "Key Right", "→", "", "Right"),
        key(0x37, "Key Return", "RETURN", "", "Return", 1.5f, kModifier)}},
      {{key(0x05, "Key Upper", "UPPER", "", "CapsLock", 1.25f, kModifier), key(0x0E, "Key A", "A", "", "A"),
        key(0x02, "Key S", "S", "", "S"), key(0x08, "Key D", "D", "", "D"), key(0x12, "Key F", "F", "", "F"),
        key(0x1C, "Key G", "G", "", "G"), key(0x18, "Key H", "H", "", "H"), key(0x26, "Key J", "J", "", "J"),
        key(0x2A, "Key K", "K", "", "K"), key(0x28, "Key L", "L", "", "L"), key(0x3A, "Key É", "É", "", ";"),
        key(0x3C, "Key Á", "Á", "", "'"), key(0x31, "Key *", "*", "'", "\\"), key(0x3B, "Key Ó", "ó", "ő", "`"),
        key(0x35, "Key Cls", "CLS", "", "Home", 1.25f, kModifier)}},
      {{key(0x03, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.5f, kShift), gap(0.25f),
        key(0x00, "Key Y", "Y", "", "Y"), key(0x0A, "Key X", "X", "", "X"), key(0x10, "Key C", "C", "", "C"),
        key(0x1E, "Key V", "V", "", "V"), key(0x1A, "Key B", "B", "", "B"), key(0x20, "Key N", "N", "", "N"),
        key(0x2C, "Key M", "M", "", "M"), key(0x2F, "Key ,", ",", ";", ","), key(0x2B, "Key .", ".", ":", "."),
        key(0x29, "Key -", "-", "í", "-"), key(0x27, "Key >", ">", "<", "/"), key(0x33, "Key Ú", "ú", "ű", "Insert"),
        gap(0.25f), key(0x03, "Key Shift", "SHIFT", "", "", 1.5f, kShift)}},
      {{gap(4.25f), key(0x19, "Key Space", "", "", "Space", 7.0f), gap(4.25f)}}};
}

std::vector<MatrixRow> key_rows(bool plate_signs) {
  const MatrixKey plus = plate_signs ? key(0x23, "Key +", "+", "?", "=") : key(0x23, "Key ;", ";", "+", "=");
  const MatrixKey slash = plate_signs ? key(0x27, "Key >", ">", "<", "/") : key(0x27, "Key /", "/", "?", "/");
  return {
      {{key(0x0D, "Key 1", "1", "!", "1"), key(0x0B, "Key 2", "2", "\"", "2"), key(0x09, "Key 3", "3", "#", "3"),
        key(0x1F, "Key 4", "4", "$", "4"), key(0x1D, "Key 5", "5", "%", "5"), key(0x1B, "Key 6", "6", "&", "6"),
        key(0x17, "Key 7", "7", plate_signs ? "/" : "'", "7"), key(0x21, "Key 8", "8", "(", "8"),
        key(0x2D, "Key 9", "9", ")", "9"), key(0x25, "Key 0", "0", plate_signs ? "=" : "", "0"),
        key(0x3E, "Key Ö", "Ö", "", "["), key(0x30, "Key Ü", "Ü", "", "]"), key(0x3B, "Key Ó", "Ó", "", "`"),
        key(0x3F, "Key Brk", "BREAK", "", "End", 1.0f, kModifier)},
       0.5f},
      {{key(0x07, "Key Ctr", "CNTR", "", "Left Ctrl, Right Ctrl", 1.0f, kShift), key(0x0C, "Key Q", "Q", "", "Q"),
        key(0x06, "Key W", "W", "", "W"), key(0x04, "Key E", "E", "", "E"), key(0x14, "Key R", "R", "", "R"),
        key(0x16, "Key T", "T", "", "T"), key(0x22, "Key Z", "Z", "", "Z"), key(0x24, "Key U", "U", "", "U"),
        key(0x2E, "Key I", "I", "", "I"), key(0x34, "Key O", "O", "", "O"), key(0x32, "Key P", "P", "", "P"),
        key(0x13, "Key Ő", "Ő", "", "PageUp"), key(0x33, "Key Ú", "Ú", "", "Insert"),
        key(0x31, "Key *", "*", plate_signs ? "'" : ":", "\\"),
        key(0x37, "Key Return", "RETURN", "", "Return", 1.0f, kModifier)}},
      {{key(0x05, "Key Upper", "UPPER", "", "CapsLock", 1.0f, kModifier), key(0x0E, "Key A", "A", "", "A"),
        key(0x02, "Key S", "S", "", "S"), key(0x08, "Key D", "D", "", "D"), key(0x12, "Key F", "F", "", "F"),
        key(0x1C, "Key G", "G", "", "G"), key(0x18, "Key H", "H", "", "H"), key(0x26, "Key J", "J", "", "J"),
        key(0x2A, "Key K", "K", "", "K"), key(0x28, "Key L", "L", "", "L"), key(0x3A, "Key É", "É", "", ";"),
        key(0x3C, "Key Á", "Á", "", "'"), key(0x15, "Key Ű", "Ű", "", "PageDown"),
        key(0x35, "Key Cls", "CLS", "", "Home", 1.0f, kModifier)},
       0.5f},
      {{key(0x03, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.0f, kShift),
        key(0x11, "Key Í", "Í", "", "Delete"), key(0x00, "Key Y", "Y", "", "Y"), key(0x0A, "Key X", "X", "", "X"),
        key(0x10, "Key C", "C", "", "C"), key(0x1E, "Key V", "V", "", "V"), key(0x1A, "Key B", "B", "", "B"),
        key(0x20, "Key N", "N", "", "N"), key(0x2C, "Key M", "M", "", "M"),
        key(0x2F, "Key ,", ",", plate_signs ? ";" : "<", ","), key(0x2B, "Key .", ".", plate_signs ? ":" : ">", "."),
        key(0x29, "Key -", "-", plate_signs ? "í" : "=", "-"), plus, slash,
        key(0x03, "Key Shift", "SHIFT", "", "", 1.0f, kShift)}},
      {{key(0x39, "Key Left", "←", "", "Left, Backspace"), key(0x01, "Key Up", "↑", "", "Up"), gap(1.0f),
        key(0x19, "Key Space", "", "", "Space", 8.0f), gap(1.0f), key(0x0F, "Key Down", "↓", "", "Down"),
        key(0x3D, "Key Right", "→", "", "Right")},
       0.5f}};
}

std::vector<MatrixRow> rows_of(KeyboardKind kind) {
  return kind == KeyboardKind::TouchPlate ? touch_plate_rows() : key_rows(kind == KeyboardKind::ColourKeys);
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind)
    : kind_(kind), matrix_(controller, rows_of(kind)) {}

bool Keyboard::down(int address) const {
  return ((matrix_.line(static_cast<std::size_t>(address / kKeysPerLine)) >> (address % kKeysPerLine)) & 1) != 0;
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(touch_plate_rows());
  bindings.merge(MatrixKeyboard::bindings(key_rows(false)));
  return bindings;
}

} // namespace vitrine::cores::primo
