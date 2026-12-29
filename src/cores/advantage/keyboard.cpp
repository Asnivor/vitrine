// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys, their places and their codes are from the Technical Manual (00464B), Appendix A.

#include "cores/advantage/keyboard.h"

#include <cstddef>
#include <utility>

namespace vitrine::cores::advantage {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey key(int number, const char* control, const char* label, const char* shifted, const char* host,
                        float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", number / 8, number % 8, host, width, look};
}

constexpr std::pair<int, KeyCodes> kCodes[] = {
    // clang-format off
    {1, {{0x7C, 0x60, 0x7C, 0x60}, 0x00, KeyCodes::kNoLock, true}},
    {2, {{0x7E, 0x5C, 0x7E, 0x1C}, 0x00, KeyCodes::kNoLock, true}},
    {3, {{0x31, 0x21, 0x31, 0x21}, 0x00, KeyCodes::kNoLock, true}},
    {4, {{0x32, 0x40, 0x32, 0x00}, 0x00, KeyCodes::kNoLock, true}},
    {5, {{0x33, 0x23, 0x33, 0x23}, 0x00, KeyCodes::kNoLock, true}},
    {6, {{0x34, 0x24, 0x34, 0x24}, 0x00, KeyCodes::kNoLock, true}},
    {7, {{0x35, 0x25, 0x35, 0x25}, 0x00, KeyCodes::kNoLock, true}},
    {8, {{0x36, 0x5E, 0x36, 0x1E}, 0x00, KeyCodes::kNoLock, true}},
    {9, {{0x37, 0x26, 0x37, 0x26}, 0x00, KeyCodes::kNoLock, true}},
    {10, {{0x38, 0x2A, 0x38, 0x2A}, 0x00, KeyCodes::kNoLock, true}},
    {11, {{0x39, 0x28, 0x39, 0x28}, 0x00, KeyCodes::kNoLock, true}},
    {12, {{0x30, 0x29, 0x30, 0x29}, 0x00, KeyCodes::kNoLock, true}},
    {13, {{0x2D, 0x5F, 0x2D, 0x1F}, 0x00, KeyCodes::kNoLock, true}},
    {14, {{0x3D, 0x2B, 0x3D, 0x2B}, 0x00, KeyCodes::kNoLock, true}},
    {15, {{0x7F, 0x7F, 0x7F, 0x7F}, 0x00, KeyCodes::kNoLock, true}},
    {16, {{0x37, 0x87, 0xB7, 0x97}, 0xBC, KeyCodes::kCursorLock, true}},
    {17, {{0x38, 0x82, 0xB8, 0x98}, 0xBD, KeyCodes::kCursorLock, true}},
    {18, {{0x39, 0x89, 0xB9, 0x99}, 0xBE, KeyCodes::kCursorLock, true}},
    {19, {{0x1B, 0x1B, 0x1B, 0x1B}, 0x00, KeyCodes::kNoLock, true}},
    {20, {{0x09, 0x09, 0x09, 0x09}, 0x00, KeyCodes::kNoLock, true}},
    {21, {{0x71, 0x51, 0x11, 0x11}, 0xD1, KeyCodes::kCapsLock, true}},
    {22, {{0x77, 0x57, 0x17, 0x17}, 0xD7, KeyCodes::kCapsLock, true}},
    {23, {{0x65, 0x45, 0x05, 0x05}, 0xC5, KeyCodes::kCapsLock, true}},
    {24, {{0x72, 0x52, 0x12, 0x12}, 0xD2, KeyCodes::kCapsLock, true}},
    {25, {{0x74, 0x54, 0x14, 0x14}, 0xD4, KeyCodes::kCapsLock, true}},
    {26, {{0x79, 0x59, 0x19, 0x19}, 0xD9, KeyCodes::kCapsLock, true}},
    {27, {{0x75, 0x55, 0x15, 0x15}, 0xD5, KeyCodes::kCapsLock, true}},
    {28, {{0x69, 0x49, 0x09, 0x09}, 0xC9, KeyCodes::kCapsLock, true}},
    {29, {{0x6F, 0x4F, 0x0F, 0x0F}, 0xCF, KeyCodes::kCapsLock, true}},
    {30, {{0x70, 0x50, 0x10, 0x10}, 0xD0, KeyCodes::kCapsLock, true}},
    {31, {{0x5B, 0x7B, 0x1B, 0x7B}, 0x00, KeyCodes::kNoLock, true}},
    {32, {{0x5D, 0x7D, 0x1D, 0x7D}, 0x00, KeyCodes::kNoLock, true}},
    {33, {{0x34, 0x88, 0xB4, 0x94}, 0xFD, KeyCodes::kCursorLock, true}},
    {34, {{0x35, 0x85, 0xB5, 0x95}, 0xBA, KeyCodes::kCursorLock, true}},
    {35, {{0x36, 0x86, 0xB6, 0x96}, 0xBB, KeyCodes::kCursorLock, true}},
    {38, {{0x61, 0x41, 0x01, 0x01}, 0xC1, KeyCodes::kCapsLock, true}},
    {39, {{0x73, 0x53, 0x13, 0x13}, 0xD3, KeyCodes::kCapsLock, true}},
    {40, {{0x64, 0x44, 0x04, 0x04}, 0xC4, KeyCodes::kCapsLock, true}},
    {41, {{0x66, 0x46, 0x06, 0x06}, 0xC6, KeyCodes::kCapsLock, true}},
    {42, {{0x67, 0x47, 0x07, 0x07}, 0xC7, KeyCodes::kCapsLock, true}},
    {43, {{0x68, 0x48, 0x08, 0x08}, 0xC8, KeyCodes::kCapsLock, true}},
    {44, {{0x6A, 0x4A, 0x0A, 0x0A}, 0xCA, KeyCodes::kCapsLock, true}},
    {45, {{0x6B, 0x4B, 0x0B, 0x0B}, 0xCB, KeyCodes::kCapsLock, true}},
    {46, {{0x6C, 0x4C, 0x0C, 0x0C}, 0xCC, KeyCodes::kCapsLock, true}},
    {47, {{0x3B, 0x3A, 0x3B, 0x3A}, 0x00, KeyCodes::kNoLock, true}},
    {48, {{0x27, 0x22, 0x27, 0x22}, 0x00, KeyCodes::kNoLock, true}},
    {49, {{0x0D, 0x0D, 0x0D, 0x0D}, 0x00, KeyCodes::kNoLock, true}},
    {50, {{0x31, 0x84, 0xB1, 0x91}, 0xFA, KeyCodes::kCursorLock, true}},
    {51, {{0x32, 0x8A, 0xB2, 0x92}, 0xFB, KeyCodes::kCursorLock, true}},
    {52, {{0x33, 0x83, 0xB3, 0x93}, 0xFC, KeyCodes::kCursorLock, true}},
    {55, {{0x7A, 0x5A, 0x1A, 0x1A}, 0xDA, KeyCodes::kCapsLock, true}},
    {56, {{0x78, 0x58, 0x18, 0x18}, 0xD8, KeyCodes::kCapsLock, true}},
    {57, {{0x63, 0x43, 0x03, 0x03}, 0xC3, KeyCodes::kCapsLock, true}},
    {58, {{0x76, 0x56, 0x16, 0x16}, 0xD6, KeyCodes::kCapsLock, true}},
    {59, {{0x62, 0x42, 0x02, 0x02}, 0xC2, KeyCodes::kCapsLock, true}},
    {60, {{0x6E, 0x4E, 0x0E, 0x0E}, 0xCE, KeyCodes::kCapsLock, true}},
    {61, {{0x6D, 0x4D, 0x0D, 0x0D}, 0xCD, KeyCodes::kCapsLock, true}},
    {62, {{0x2C, 0x3C, 0x2C, 0x3C}, 0x00, KeyCodes::kNoLock, true}},
    {63, {{0x2E, 0x3E, 0x2E, 0x3E}, 0x00, KeyCodes::kNoLock, true}},
    {64, {{0x2F, 0x3F, 0x2F, 0x3F}, 0x00, KeyCodes::kNoLock, true}},
    {66, {{0x30, 0x30, 0x30, 0x30}, 0x00, KeyCodes::kNoLock, true}},
    {67, {{0x2E, 0x2E, 0x2E, 0x2E}, 0x00, KeyCodes::kNoLock, true}},
    {68, {{0x0D, 0x0D, 0x0D, 0x0D}, 0x00, KeyCodes::kNoLock, true}},
    {69, {{0x20, 0x20, 0x20, 0x20}, 0x00, KeyCodes::kNoLock, true}},
    {70, {{0xDB, 0xEA, 0xDB, 0xEA}, 0x9B, KeyCodes::kNoLock, true}},
    {71, {{0xDC, 0xEB, 0xDC, 0xEB}, 0x9C, KeyCodes::kNoLock, true}},
    {72, {{0xDD, 0xEC, 0xDD, 0xEC}, 0x9D, KeyCodes::kNoLock, true}},
    {73, {{0xDE, 0xED, 0xDE, 0xED}, 0x9E, KeyCodes::kNoLock, true}},
    {74, {{0xDF, 0xEE, 0xDF, 0xEE}, 0x9F, KeyCodes::kNoLock, true}},
    {75, {{0xE0, 0xEF, 0xE0, 0xEF}, 0xA0, KeyCodes::kNoLock, true}},
    {76, {{0xE1, 0xF0, 0xE1, 0xF0}, 0xA1, KeyCodes::kNoLock, true}},
    {77, {{0xE2, 0xF1, 0xE2, 0xF1}, 0xA2, KeyCodes::kNoLock, true}},
    {78, {{0xE3, 0xF2, 0xE3, 0xF2}, 0xA3, KeyCodes::kNoLock, true}},
    {79, {{0xE4, 0xF3, 0xE4, 0xF3}, 0xA4, KeyCodes::kNoLock, true}},
    {80, {{0xE5, 0xF4, 0xE5, 0xF4}, 0xA5, KeyCodes::kNoLock, true}},
    {81, {{0xE6, 0xF5, 0xE6, 0xF5}, 0xA6, KeyCodes::kNoLock, true}},
    {82, {{0xE7, 0xF6, 0xE7, 0xF6}, 0xA7, KeyCodes::kNoLock, true}},
    {83, {{0xE8, 0xF7, 0xE8, 0xF7}, 0xA8, KeyCodes::kNoLock, true}},
    {84, {{0xE9, 0xF8, 0xE9, 0xF8}, 0xA9, KeyCodes::kNoLock, true}},
    {85, {{0x2D, 0x2D, 0x2D, 0x2D}, 0x00, KeyCodes::kNoLock, true}},
    {86, {{0x2C, 0x2C, 0x2C, 0x2C}, 0x00, KeyCodes::kNoLock, true}},
    // clang-format on
};

} // namespace

const std::array<KeyCodes, kKeys>& key_codes() {
  static constexpr std::array<KeyCodes, kKeys> kTable = [] {
    std::array<KeyCodes, kKeys> table{};
    for (const auto& [number, codes] : kCodes) {
      table[static_cast<std::size_t>(number)] = codes;
    }
    return table;
  }();
  return kTable;
}

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(70, "Key F1", "F1", "", "F1", 1.0f, kModifier), key(71, "Key F2", "F2", "", "F2", 1.0f, kModifier),
        key(72, "Key F3", "F3", "", "F3", 1.0f, kModifier), key(73, "Key F4", "F4", "", "F4", 1.0f, kModifier),
        key(74, "Key F5", "F5", "", "F5", 1.0f, kModifier), key(75, "Key F6", "F6", "", "F6", 1.0f, kModifier),
        key(76, "Key F7", "F7", "", "F7", 1.0f, kModifier), key(77, "Key F8", "F8", "", "F8", 1.0f, kModifier),
        key(78, "Key F9", "F9", "", "F9", 1.0f, kModifier), key(79, "Key F10", "F10", "", "F10", 1.0f, kModifier),
        key(80, "Key F11", "F11", "", "F11", 1.0f, kModifier), key(81, "Key F12", "F12", "", "F12", 1.0f, kModifier),
        key(82, "Key F13", "F13", "", "Left Alt+1", 1.0f, kModifier),
        key(83, "Key F14", "F14", "", "Left Alt+2", 1.0f, kModifier),
        key(84, "Key F15", "F15", "", "Left Alt+3", 1.0f, kModifier),
        key(85, "Key Pad -", "-", "", "Keypad -", 1.0f, kModifier),
        key(86, "Key Pad ,", ",", "", "Keypad +", 1.0f, kModifier),
        key(87, "Key Cursor Lock", "CURSR LOCK", "", "NumLock", 1.0f, kModifier)}},
      {{key(1, "Key `", "¦", "`", "`"), key(2, "Key \\", "~", "\\", "\\"), key(3, "Key 1", "1", "!", "1"),
        key(4, "Key 2", "2", "@", "2"), key(5, "Key 3", "3", "#", "3"), key(6, "Key 4", "4", "$", "4"),
        key(7, "Key 5", "5", "%", "5"), key(8, "Key 6", "6", "^", "6"), key(9, "Key 7", "7", "&", "7"),
        key(10, "Key 8", "8", "*", "8"), key(11, "Key 9", "9", "(", "9"), key(12, "Key 0", "0", ")", "0"),
        key(13, "Key -", "-", "_", "-"), key(14, "Key =", "=", "+", "="),
        key(15, "Key Delete", "⌫", "", "Backspace, Delete", 1.2f, kModifier),
        key(16, "Key Pad 7", "7", "↖", "Keypad 7"), key(17, "Key Pad 8", "8", "↑", "Keypad 8"),
        key(18, "Key Pad 9", "9", "↗", "Keypad 9")}},
      {{key(19, "Key Esc", "ESC", "", "PageUp", 1.0f, kModifier), key(20, "Key Tab", "TAB", "", "Tab", 1.4f, kModifier),
        key(21, "Key Q", "Q", "", "Q"), key(22, "Key W", "W", "", "W"), key(23, "Key E", "E", "", "E"),
        key(24, "Key R", "R", "", "R"), key(25, "Key T", "T", "", "T"), key(26, "Key Y", "Y", "", "Y"),
        key(27, "Key U", "U", "", "U"), key(28, "Key I", "I", "", "I"), key(29, "Key O", "O", "", "O"),
        key(30, "Key P", "P", "", "P"), key(31, "Key [", "[", "{", "["), key(32, "Key ]", "]", "}", "]"),
        key(49, "Key Return", "", "", "Return", 1.0f, kModifier), key(33, "Key Pad 4", "4", "←", "Keypad 4"),
        key(34, "Key Pad 5", "5", "○", "Keypad 5"), key(35, "Key Pad 6", "6", "→", "Keypad 6")}},
      {{key(36, "Key Cmnd", "CMND", "", "Left Alt", 1.0f, kShift),
        key(37, "Key Control", "CONTROL", "", "Left Ctrl, Right Ctrl", 1.7f, kShift), key(38, "Key A", "A", "", "A"),
        key(39, "Key S", "S", "", "S"), key(40, "Key D", "D", "", "D"), key(41, "Key F", "F", "", "F"),
        key(42, "Key G", "G", "", "G"), key(43, "Key H", "H", "", "H"), key(44, "Key J", "J", "", "J"),
        key(45, "Key K", "K", "", "K"), key(46, "Key L", "L", "", "L"), key(47, "Key ;", ";", ":", ";"),
        key(48, "Key '", "'", "\"", "'"), key(49, "Key Return", "RETURN", "", "Return", 1.7f, kModifier),
        key(50, "Key Pad 1", "1", "↙", "Keypad 1"), key(51, "Key Pad 2", "2", "↓", "Keypad 2"),
        key(52, "Key Pad 3", "3", "↘", "Keypad 3")}},
      {{key(53, "Key All Caps", "ALL CAPS", "", "CapsLock", 1.0f, kModifier),
        key(54, "Key Left Shift", "SHIFT", "", "Left Shift", 2.2f, kShift), key(55, "Key Z", "Z", "", "Z"),
        key(56, "Key X", "X", "", "X"), key(57, "Key C", "C", "", "C"), key(58, "Key V", "V", "", "V"),
        key(59, "Key B", "B", "", "B"), key(60, "Key N", "N", "", "N"), key(61, "Key M", "M", "", "M"),
        key(62, "Key ,", ",", "<", ","), key(63, "Key .", ".", ">", "."), key(64, "Key /", "/", "?", "/"),
        key(65, "Key Right Shift", "SHIFT", "", "Right Shift", 2.2f, kShift),
        key(66, "Key Pad 0", "0", "", "Keypad 0", 2.0f), key(67, "Key Pad .", ".", "", "Keypad .")}},
      {{key(69, "Key Space", "", "", "Space", 8.0f),
        key(68, "Key Enter", "ENTER", "", "Keypad Enter", 1.4f, kModifier)},
       3.8f}};
}

} // namespace vitrine::cores::advantage
