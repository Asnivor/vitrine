// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0
//               src/mame/fujitsu/fm7.cpp (fm7_key_list: the codes of the characters, which this keyboard shares)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sueyasu
// Derived from: fm11-emulator src/frontend/SdlGuestKeyboard.h @ 8e517dd (github.com/sueyasu/fm11-emulator: the codes of
// the
//   function and cursor keys)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fm11/keyboard.h"

#include <utility>

namespace vitrine::cores::fm11 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

// The keyboard repeats a key held for 0.7 s, every 70 ms, as the FM-7's does.
constexpr int kFirstRepeat = 39;
constexpr int kNextRepeat = 4;
constexpr int kRecognition = 0x0050; // what it says of itself once the display's program listens

enum Shift : std::uint8_t { kAlone, kShifted, kControlled, kGraphic, kKana, kKanaShifted, kShifts };

struct KeyCodes {
  const char* control;
  std::array<std::uint16_t, kShifts> codes; // 0: none
};

constexpr KeyCodes kCodes[] = {
    {"Key PF1", {0x101, 0x121, 0x101, 0x101, 0x101, 0x121}},   {"Key PF2", {0x102, 0x122, 0x102, 0x102, 0x102, 0x122}},
    {"Key PF3", {0x103, 0x123, 0x103, 0x103, 0x103, 0x123}},   {"Key PF4", {0x104, 0x124, 0x104, 0x104, 0x104, 0x124}},
    {"Key PF5", {0x105, 0x125, 0x105, 0x105, 0x105, 0x125}},   {"Key PF6", {0x106, 0x126, 0x106, 0x106, 0x106, 0x126}},
    {"Key PF7", {0x107, 0x127, 0x107, 0x107, 0x107, 0x127}},   {"Key PF8", {0x108, 0x128, 0x108, 0x108, 0x108, 0x128}},
    {"Key PF9", {0x109, 0x129, 0x109, 0x109, 0x109, 0x129}},   {"Key PF10", {0x10A, 0x12A, 0x10A, 0x10A, 0x10A, 0x12A}},
    {"Key ESC", {0x1B, 0x1B, 0x1B, 0x1B, 0x1B, 0x1B}},         {"Key 1", {0x31, 0x21, 0xF9, 0xF9, 0xC7, 0x00}},
    {"Key 2", {0x32, 0x22, 0xFA, 0xFA, 0xCC, 0x00}},           {"Key 3", {0x33, 0x23, 0xFB, 0xFB, 0xB1, 0xA7}},
    {"Key 4", {0x34, 0x24, 0xFC, 0xFC, 0xB3, 0xA9}},           {"Key 5", {0x35, 0x25, 0xF2, 0xF2, 0xB4, 0xAA}},
    {"Key 6", {0x36, 0x26, 0xF3, 0xF3, 0xB5, 0xAB}},           {"Key 7", {0x37, 0x27, 0xF4, 0xF4, 0xD4, 0xAC}},
    {"Key 8", {0x38, 0x28, 0xF5, 0xF5, 0xD5, 0xAD}},           {"Key 9", {0x39, 0x29, 0xF6, 0xF6, 0xD6, 0xAE}},
    {"Key 0", {0x30, 0x00, 0xF7, 0xF7, 0xDC, 0xA6}},           {"Key -", {0x2D, 0x3D, 0x1E, 0x8C, 0xCE, 0x00}},
    {"Key ^", {0x5E, 0x7E, 0x1C, 0x8B, 0xCD, 0x00}},           {"Key Yen", {0x5C, 0x7C, 0xF1, 0xF1, 0xB0, 0x00}},
    {"Key BS", {0x08, 0x08, 0x08, 0x08, 0x08, 0x08}},          {"Key INS", {0x110, 0x110, 0x110, 0x110, 0x110, 0x110}},
    {"Key DEL", {0x114, 0x114, 0x114, 0x114, 0x114, 0x114}},   {"Key KP*", {0x2A, 0x2A, 0x00, 0x98, 0x2A, 0x2A}},
    {"Key KP/", {0x2F, 0x2F, 0x00, 0x91, 0x2F, 0x2F}},         {"Key KP+", {0x2B, 0x2B, 0x00, 0x99, 0x2B, 0x2B}},
    {"Key KP-", {0x2D, 0x2D, 0x00, 0xEE, 0x2D, 0x2D}},         {"Key TAB", {0x09, 0x09, 0x09, 0x09, 0x09, 0x09}},
    {"Key Q", {0x71, 0x51, 0x11, 0xFD, 0xC0, 0x00}},           {"Key W", {0x77, 0x57, 0x17, 0xF8, 0xC3, 0x00}},
    {"Key E", {0x65, 0x45, 0x05, 0xE4, 0xB2, 0xA8}},           {"Key R", {0x72, 0x52, 0x12, 0xE5, 0xBD, 0x00}},
    {"Key T", {0x74, 0x54, 0x14, 0x9C, 0xB6, 0x00}},           {"Key Y", {0x79, 0x59, 0x19, 0x9D, 0xDD, 0x00}},
    {"Key U", {0x75, 0x55, 0x15, 0xF0, 0xC5, 0x00}},           {"Key I", {0x69, 0x49, 0x09, 0xE8, 0xC6, 0x00}},
    {"Key O", {0x6F, 0x4F, 0x0F, 0xE9, 0xD7, 0x00}},           {"Key P", {0x70, 0x50, 0x10, 0x8D, 0xBE, 0x00}},
    {"Key @", {0x40, 0x60, 0x00, 0x8A, 0xDE, 0x00}},           {"Key [", {0x5B, 0x7B, 0x1B, 0xED, 0xDF, 0xA2}},
    {"Key RETURN", {0x0D, 0x0D, 0x00, 0x0D, 0x0D, 0x0D}},      {"Key HOME", {0x115, 0x115, 0x115, 0x115, 0x115, 0x115}},
    {"Key Up", {0x116, 0x136, 0x116, 0x116, 0x116, 0x136}},    {"Key KP7", {0x37, 0x37, 0x00, 0xE1, 0x37, 0x37}},
    {"Key KP8", {0x38, 0x38, 0x00, 0xE2, 0x38, 0x38}},         {"Key KP9", {0x39, 0x39, 0x00, 0xE3, 0x39, 0x39}},
    {"Key KP=", {0x3D, 0x3D, 0x00, 0xEF, 0x3D, 0x3D}},         {"Key A", {0x61, 0x41, 0x01, 0x95, 0xC1, 0x00}},
    {"Key S", {0x73, 0x53, 0x13, 0x96, 0xC4, 0x00}},           {"Key D", {0x64, 0x44, 0x04, 0xE6, 0xBC, 0x00}},
    {"Key F", {0x66, 0x46, 0x06, 0xE7, 0xCA, 0x00}},           {"Key G", {0x67, 0x47, 0x07, 0x9E, 0xB7, 0x00}},
    {"Key H", {0x68, 0x48, 0x08, 0x9F, 0xB8, 0x00}},           {"Key J", {0x6A, 0x4A, 0x0A, 0xEA, 0xCF, 0x00}},
    {"Key K", {0x6B, 0x4B, 0x0B, 0xEB, 0xC9, 0x00}},           {"Key L", {0x6C, 0x4C, 0x0C, 0x8E, 0xD8, 0x00}},
    {"Key ;", {0x3B, 0x2B, 0x00, 0x99, 0xDA, 0x00}},           {"Key :", {0x3A, 0x2A, 0x00, 0x94, 0xB9, 0x00}},
    {"Key ]", {0x5D, 0x7D, 0x1D, 0xEC, 0xD1, 0xA3}},           {"Key Left", {0x118, 0x138, 0x118, 0x118, 0x118, 0x138}},
    {"Key Right", {0x119, 0x139, 0x119, 0x119, 0x119, 0x139}}, {"Key KP4", {0x34, 0x34, 0x00, 0x93, 0x34, 0x34}},
    {"Key KP5", {0x35, 0x35, 0x00, 0x8F, 0x35, 0x35}},         {"Key KP6", {0x36, 0x36, 0x00, 0x92, 0x36, 0x36}},
    {"Key KP,", {0x2C, 0x2C, 0x00, 0x00, 0x2C, 0x2C}},         {"Key Z", {0x7A, 0x5A, 0x1A, 0x80, 0xC2, 0xAF}},
    {"Key X", {0x78, 0x58, 0x18, 0x81, 0xBB, 0x00}},           {"Key C", {0x63, 0x43, 0x03, 0x82, 0xBF, 0x00}},
    {"Key V", {0x76, 0x56, 0x16, 0x83, 0xCB, 0x00}},           {"Key B", {0x62, 0x42, 0x02, 0x84, 0xBA, 0x00}},
    {"Key N", {0x6E, 0x4E, 0x0E, 0x85, 0xD0, 0x00}},           {"Key M", {0x6D, 0x4D, 0x0D, 0x86, 0xD3, 0x00}},
    {"Key ,", {0x2C, 0x3C, 0x00, 0x87, 0xC8, 0xA4}},           {"Key .", {0x2E, 0x3E, 0x00, 0x88, 0xD9, 0xA1}},
    {"Key /", {0x2F, 0x3F, 0x00, 0x97, 0xD2, 0xA5}},           {"Key _", {0x22, 0x5F, 0x1F, 0xE0, 0xDB, 0x00}},
    {"Key Down", {0x117, 0x137, 0x117, 0x117, 0x117, 0x137}},  {"Key KP1", {0x31, 0x31, 0x00, 0x9A, 0x31, 0x31}},
    {"Key KP2", {0x32, 0x32, 0x00, 0x90, 0x32, 0x32}},         {"Key KP3", {0x33, 0x33, 0x00, 0x9B, 0x33, 0x33}},
    {"Key KPENTER", {0x0D, 0x0D, 0x00, 0x0D, 0x0D, 0x0D}},     {"Key SPACE", {0x20, 0x20, 0x20, 0x20, 0x20, 0x20}},
    {"Key KP0", {0x30, 0x30, 0x00, 0x00, 0x30, 0x30}},         {"Key KP.", {0x2E, 0x2E, 0x00, 0x2E, 0x2E, 0x2E}},
};

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key PF1", "PF1", "", "", -1, 0, "F1", 1.5f, kAccent},
        {"Key PF2", "PF2", "", "", -1, 0, "F2", 1.5f, kAccent},
        {"Key PF3", "PF3", "", "", -1, 0, "F3", 1.5f, kAccent},
        {"Key PF4", "PF4", "", "", -1, 0, "F4", 1.5f, kAccent},
        {"Key PF5", "PF5", "", "", -1, 0, "F5", 1.5f, kAccent},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key PF6", "PF6", "", "", -1, 0, "F6", 1.5f, kAccent},
        {"Key PF7", "PF7", "", "", -1, 0, "F7", 1.5f, kAccent},
        {"Key PF8", "PF8", "", "", -1, 0, "F8", 1.5f, kAccent},
        {"Key PF9", "PF9", "", "", -1, 0, "F9", 1.5f, kAccent},
        {"Key PF10", "PF10", "", "", -1, 0, "F10", 1.5f, kAccent},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key BREAK", "BREAK", "", "", -1, 0, "End", 1.5f, kAccent}},
       0.0f},
      {{{"Key ESC", "ESC", "", "", -1, 0, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "ヌ", -1, 0, "1", 1.0f, kPlain},
        {"Key 2", "2", "\"", "フ", -1, 0, "2", 1.0f, kPlain},
        {"Key 3", "3", "#", "ア", -1, 0, "3", 1.0f, kPlain},
        {"Key 4", "4", "$", "ウ", -1, 0, "4", 1.0f, kPlain},
        {"Key 5", "5", "%", "エ", -1, 0, "5", 1.0f, kPlain},
        {"Key 6", "6", "&", "オ", -1, 0, "6", 1.0f, kPlain},
        {"Key 7", "7", "'", "ヤ", -1, 0, "7", 1.0f, kPlain},
        {"Key 8", "8", "(", "ユ", -1, 0, "8", 1.0f, kPlain},
        {"Key 9", "9", ")", "ヨ", -1, 0, "9", 1.0f, kPlain},
        {"Key 0", "0", "", "ワ", -1, 0, "0", 1.0f, kPlain},
        {"Key -", "-", "=", "ホ", -1, 0, "-", 1.0f, kPlain},
        {"Key ^", "^", "~", "ヘ", -1, 0, "=", 1.0f, kPlain},
        {"Key Yen", "¥", "|", "ー", -1, 0, "`", 1.0f, kPlain},
        {"Key BS", "BS", "", "", -1, 0, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key INS", "INS", "", "", -1, 0, "Insert", 1.0f, kModifier},
        {"Key DEL", "DEL", "", "", -1, 0, "Delete", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key KP*", "*", "", "", -1, 0, "Keypad *", 1.0f, kPlain},
        {"Key KP/", "/", "", "", -1, 0, "Keypad /", 1.0f, kPlain},
        {"Key KP+", "+", "", "", -1, 0, "Keypad +", 1.0f, kPlain},
        {"Key KP-", "-", "", "", -1, 0, "Keypad -", 1.0f, kPlain}},
       0.0f},
      {{{"Key TAB", "TAB", "", "", -1, 0, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "タ", -1, 0, "Q", 1.0f, kPlain},
        {"Key W", "W", "", "テ", -1, 0, "W", 1.0f, kPlain},
        {"Key E", "E", "", "イ", -1, 0, "E", 1.0f, kPlain},
        {"Key R", "R", "", "ス", -1, 0, "R", 1.0f, kPlain},
        {"Key T", "T", "", "カ", -1, 0, "T", 1.0f, kPlain},
        {"Key Y", "Y", "", "ン", -1, 0, "Y", 1.0f, kPlain},
        {"Key U", "U", "", "ナ", -1, 0, "U", 1.0f, kPlain},
        {"Key I", "I", "", "ニ", -1, 0, "I", 1.0f, kPlain},
        {"Key O", "O", "", "ラ", -1, 0, "O", 1.0f, kPlain},
        {"Key P", "P", "", "セ", -1, 0, "P", 1.0f, kPlain},
        {"Key @", "@", "`", "゛", -1, 0, "[", 1.0f, kPlain},
        {"Key [", "[", "{", "゜", -1, 0, "]", 1.0f, kPlain},
        {"Key RETURN", "RETURN", "", "", -1, 0, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key HOME", "HOME", "", "", -1, 0, "Home", 1.0f, kModifier},
        {"Key Up", "↑", "", "", -1, 0, "Up", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key KP7", "7", "", "", -1, 0, "Keypad 7", 1.0f, kPlain},
        {"Key KP8", "8", "", "", -1, 0, "Keypad 8", 1.0f, kPlain},
        {"Key KP9", "9", "", "", -1, 0, "Keypad 9", 1.0f, kPlain},
        {"Key KP=", "=", "", "", -1, 0, "Keypad =", 1.0f, kPlain}},
       0.0f},
      {{{"Key CTRL", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "チ", -1, 0, "A", 1.0f, kPlain},
        {"Key S", "S", "", "ト", -1, 0, "S", 1.0f, kPlain},
        {"Key D", "D", "", "シ", -1, 0, "D", 1.0f, kPlain},
        {"Key F", "F", "", "ハ", -1, 0, "F", 1.0f, kPlain},
        {"Key G", "G", "", "キ", -1, 0, "G", 1.0f, kPlain},
        {"Key H", "H", "", "ク", -1, 0, "H", 1.0f, kPlain},
        {"Key J", "J", "", "マ", -1, 0, "J", 1.0f, kPlain},
        {"Key K", "K", "", "ノ", -1, 0, "K", 1.0f, kPlain},
        {"Key L", "L", "", "リ", -1, 0, "L", 1.0f, kPlain},
        {"Key ;", ";", "+", "レ", -1, 0, ";", 1.0f, kPlain},
        {"Key :", ":", "*", "ケ", -1, 0, "'", 1.0f, kPlain},
        {"Key ]", "]", "}", "ム", -1, 0, "\\", 1.0f, kPlain},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Left", "←", "", "", -1, 0, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", -1, 0, "Right", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key KP4", "4", "", "", -1, 0, "Keypad 4", 1.0f, kPlain},
        {"Key KP5", "5", "", "", -1, 0, "Keypad 5", 1.0f, kPlain},
        {"Key KP6", "6", "", "", -1, 0, "Keypad 6", 1.0f, kPlain},
        {"Key KP,", ",", "", "", -1, 0, "Keypad ,", 1.0f, kPlain}},
       0.0f},
      {{{"Key SHIFT", "SHIFT", "", "", -1, 0, "Left Shift", 2.25f, kShift},
        {"Key Z", "Z", "", "ツ", -1, 0, "Z", 1.0f, kPlain},
        {"Key X", "X", "", "サ", -1, 0, "X", 1.0f, kPlain},
        {"Key C", "C", "", "ソ", -1, 0, "C", 1.0f, kPlain},
        {"Key V", "V", "", "ヒ", -1, 0, "V", 1.0f, kPlain},
        {"Key B", "B", "", "コ", -1, 0, "B", 1.0f, kPlain},
        {"Key N", "N", "", "ミ", -1, 0, "N", 1.0f, kPlain},
        {"Key M", "M", "", "モ", -1, 0, "M", 1.0f, kPlain},
        {"Key ,", ",", "<", "ネ", -1, 0, ",", 1.0f, kPlain},
        {"Key .", ".", ">", "ル", -1, 0, ".", 1.0f, kPlain},
        {"Key /", "/", "?", "メ", -1, 0, "/", 1.0f, kPlain},
        {"Key _", "\"", "_", "ロ", -1, 0, "NonUSBackslash", 1.0f, kPlain},
        {"Key RSHIFT", "SHIFT", "", "", -1, 0, "Right Shift", 1.75f, kShift},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Down", "↓", "", "", -1, 0, "Down", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key KP1", "1", "", "", -1, 0, "Keypad 1", 1.0f, kPlain},
        {"Key KP2", "2", "", "", -1, 0, "Keypad 2", 1.0f, kPlain},
        {"Key KP3", "3", "", "", -1, 0, "Keypad 3", 1.0f, kPlain},
        {"Key KPENTER", "ENTER", "", "", -1, 0, "Keypad Enter", 1.0f, kModifier}},
       0.0f},
      {{{"Key CAPS", "CAPS", "", "", -1, 0, "CapsLock", 1.25f, kModifier},
        {"Key GRAPH", "GRAPH", "", "", -1, 0, "Left Alt", 1.25f, kShift},
        {"Key SPACE", "", "", "", -1, 0, "Space", 7.0f, kPlain},
        {"Key KANA", "KANA", "", "", -1, 0, "Right Alt", 1.25f, kModifier},
        {"", "", "", "", -1, 0, "", 6.25f},
        {"Key KP0", "0", "", "", -1, 0, "Keypad 0", 2.0f, kPlain},
        {"Key KP.", ".", "", "", -1, 0, "Keypad .", 1.0f, kPlain}},
       2.0f},
  };
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, keyboard_rows()), break_(keys_.key_index("Key BREAK")),
      left_shift_(keys_.key_index("Key SHIFT")), right_shift_(keys_.key_index("Key RSHIFT")),
      control_(keys_.key_index("Key CTRL")), graph_(keys_.key_index("Key GRAPH")), caps_(keys_.key_index("Key CAPS")),
      kana_(keys_.key_index("Key KANA")) {
  for (const KeyCodes& key : kCodes) {
    typed_.push_back(keys_.key_index(key.control));
  }
  held_.assign(typed_.size(), std::uint8_t{0});
}

void Keyboard::reset() {
  waiting_ = 0;
  repeated_ = -1;
  repeat_wait_ = 0;
}

void Keyboard::introduce() {
  // It comes before anything typed while the machine started.
  reset();
  send(kRecognition);
}

void Keyboard::send(int code) {
  if (code != 0 && waiting_ < static_cast<int>(queue_.size())) {
    queue_[static_cast<std::size_t>(waiting_)] = static_cast<std::uint16_t>(code);
    ++waiting_;
  }
}

int Keyboard::take() {
  const int code = queue_[0];
  for (std::size_t place = 1; place < queue_.size(); ++place) {
    queue_[place - 1] = queue_[place];
  }
  --waiting_;
  return code;
}

int Keyboard::code_of(std::size_t key) const {
  const auto& codes = kCodes[key].codes;
  const bool shift = keys_.pressed(left_shift_) || keys_.pressed(right_shift_);
  if (kana_on_) {
    return codes[shift ? kKanaShifted : kKana];
  }
  if (keys_.pressed(control_)) {
    return codes[kControlled];
  }
  if (keys_.pressed(graph_)) {
    return codes[kGraphic];
  }
  const bool letter = codes[kAlone] >= 'a' && codes[kAlone] <= 'z';
  return codes[shift != (letter && caps_on_) ? kShifted : kAlone];
}

bool Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const auto pressed = [this](std::size_t key, bool& held) {
    const bool down = keys_.pressed(key);
    return std::exchange(held, down) != down && down;
  };
  if (pressed(caps_, caps_held_)) {
    caps_on_ = !caps_on_;
  }
  if (pressed(kana_, kana_held_)) {
    kana_on_ = !kana_on_;
  }
  for (std::size_t key = 0; key < typed_.size(); ++key) {
    const bool down = keys_.pressed(typed_[key]);
    if (down && held_[key] == 0) {
      send(code_of(key));
      repeated_ = static_cast<int>(key);
      repeat_wait_ = kFirstRepeat;
    }
    held_[key] = down ? 1 : 0;
  }
  if (repeated_ >= 0) {
    const auto key = static_cast<std::size_t>(repeated_);
    if (held_[key] == 0) {
      repeated_ = -1;
    } else if (--repeat_wait_ < 0) {
      if (waiting_ == 0) { // a program that takes no keys isn't sent a row of them
        send(code_of(key));
      }
      repeat_wait_ = kNextRepeat;
    }
  }
  return pressed(break_, break_held_);
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> lit;
  if (caps_on_) {
    lit.emplace_back("Key CAPS");
  }
  if (kana_on_) {
    lit.emplace_back("Key KANA");
  }
  return lit;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("fm11_keyboard", 1, [&] {
    archive.sync_array("queue", std::span(queue_));
    archive.sync("waiting", waiting_);
    archive.sync_array("held", std::span(held_));
    archive.sync("repeated", repeated_);
    archive.sync("repeat_wait", repeat_wait_);
    archive.sync("caps_on", caps_on_);
    archive.sync("kana_on", kana_on_);
    archive.sync("caps_held", caps_held_);
    archive.sync("kana_held", kana_held_);
    archive.sync("break_held", break_held_);
  });
}

} // namespace vitrine::cores::fm11
