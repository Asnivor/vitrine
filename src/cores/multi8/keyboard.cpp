// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The two ports and the codes are those the ROM expects and MAME's driver documents (src/mame/mitsubishi/multi8.cpp,
// BSD-3-Clause, Angelo Salese); the kana and graphics codes were compared with the key caps in a photograph. The rows
// are those of the photograph (docs/multi8.md section 10).

#include "cores/multi8/keyboard.h"

#include <string_view>

namespace vitrine::cores::multi8 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

// The status port.
constexpr std::uint8_t kNewKey = 0x01;
constexpr std::uint8_t kNoKeyHeld = 0x08;
constexpr std::uint8_t kFunctionKey = 0x40;
constexpr std::uint8_t kShiftHeld = 0x80;
constexpr std::uint8_t kGreetingCode = 0x03;

constexpr std::uint8_t kControlMask = 0x1F;
constexpr std::uint8_t kLetterCase = 0x20;

// Fixed keys send the same whatever the locks say. The ROM itself tells F1 from a shifted one, by the status.
enum class Kind : std::uint8_t { Character, Fixed, Function };

struct Codes {
  std::uint8_t normal;
  std::uint8_t shifted;
  std::uint8_t graph = 0; // 0: none
  std::uint8_t kana = 0;
  std::uint8_t shifted_kana = 0;
};
struct KeyCodes {
  std::string_view control;
  Codes codes;
  Kind kind = Kind::Character;
};
constexpr std::array<KeyCodes, 82> kKeys = {{
    {"Key 1", {0x31, 0x21, 0xF8, 0xC7, 0x00}},       {"Key 2", {0x32, 0x22, 0xF9, 0xCC, 0x00}},
    {"Key 3", {0x33, 0x23, 0xFA, 0xB1, 0xA7}},       {"Key 4", {0x34, 0x24, 0xFB, 0xB3, 0xA9}},
    {"Key 5", {0x35, 0x25, 0xF2, 0xB4, 0xAA}},       {"Key 6", {0x36, 0x26, 0xF3, 0xB5, 0xAB}},
    {"Key 7", {0x37, 0x27, 0xF4, 0xD4, 0xAC}},       {"Key 8", {0x38, 0x28, 0xF5, 0xD5, 0xAD}},
    {"Key 9", {0x39, 0x29, 0xF6, 0xD6, 0xAE}},       {"Key 0", {0x30, 0x00, 0xF7, 0xDC, 0xA6}},
    {"Key -", {0x2D, 0x3D, 0x8C, 0xCE, 0x00}},       {"Key ^", {0x5E, 0x7E, 0x8B, 0xCD, 0x00}},
    {"Key Yen", {0x5C, 0x7C, 0xF1, 0xB0, 0x00}},     {"Key @", {0x40, 0x60, 0x8A, 0xDE, 0x00}},
    {"Key [", {0x5B, 0x7B, 0xE1, 0xDF, 0xA2}},       {"Key ;", {0x3B, 0x2B, 0x89, 0xDA, 0x00}},
    {"Key :", {0x3A, 0x2A, 0x94, 0xB9, 0x00}},       {"Key ]", {0x5D, 0x7D, 0xE2, 0xD1, 0xA3}},
    {"Key ,", {0x2C, 0x3C, 0x87, 0xC8, 0xA4}},       {"Key .", {0x2E, 0x3E, 0x88, 0xD9, 0xA1}},
    {"Key /", {0x2F, 0x3F, 0x97, 0xD2, 0xA5}},       {"Key _", {0x5F, 0x5F, 0xE3, 0xDB, 0x00}},
    {"Key A", {0x41, 0x61, 0xEC, 0xC1, 0x00}},       {"Key B", {0x42, 0x62, 0x84, 0xBA, 0x00}},
    {"Key C", {0x43, 0x63, 0x82, 0xBF, 0x00}},       {"Key D", {0x44, 0x64, 0x9F, 0xBC, 0x00}},
    {"Key E", {0x45, 0x65, 0x9D, 0xB2, 0xA8}},       {"Key F", {0x46, 0x66, 0xE6, 0xCA, 0x00}},
    {"Key G", {0x47, 0x67, 0xE7, 0xB7, 0x00}},       {"Key H", {0x48, 0x68, 0xF0, 0xB8, 0x00}},
    {"Key I", {0x49, 0x69, 0xE8, 0xC6, 0x00}},       {"Key J", {0x4A, 0x6A, 0xEA, 0xCF, 0x00}},
    {"Key K", {0x4B, 0x6B, 0xEB, 0xC9, 0x00}},       {"Key L", {0x4C, 0x6C, 0x8E, 0xD8, 0x00}},
    {"Key M", {0x4D, 0x6D, 0x86, 0xD3, 0x00}},       {"Key N", {0x4E, 0x6E, 0x85, 0xD0, 0x00}},
    {"Key O", {0x4F, 0x6F, 0xE9, 0xD7, 0x00}},       {"Key P", {0x50, 0x70, 0x8D, 0xBE, 0x00}},
    {"Key Q", {0x51, 0x71, 0xED, 0xC0, 0x00}},       {"Key R", {0x52, 0x72, 0xE4, 0xBD, 0x00}},
    {"Key S", {0x53, 0x73, 0x9E, 0xC4, 0x00}},       {"Key T", {0x54, 0x74, 0xE5, 0xB6, 0x00}},
    {"Key U", {0x55, 0x75, 0xEF, 0xC5, 0x00}},       {"Key V", {0x56, 0x76, 0x83, 0xCB, 0x00}},
    {"Key W", {0x57, 0x77, 0x9C, 0xC3, 0x00}},       {"Key X", {0x58, 0x78, 0x81, 0xBB, 0x00}},
    {"Key Y", {0x59, 0x79, 0xEE, 0xDD, 0x00}},       {"Key Z", {0x5A, 0x7A, 0x80, 0xC2, 0xAF}},
    {"Key Break", {0x03, 0x03}, Kind::Fixed},        {"Key Hard Copy", {0x10, 0x10}, Kind::Fixed},
    {"Key Erase Line", {0x15, 0x15}, Kind::Fixed},   {"Key Esc", {0x1B, 0x1B}, Kind::Fixed},
    {"Key Tab", {0x09, 0x09}, Kind::Fixed},          {"Key BS", {0x08, 0x08}, Kind::Fixed},
    {"Key Return", {0x0D, 0x0D}, Kind::Fixed},       {"Key Space", {0x20, 0x20}, Kind::Fixed},
    {"Key Ins", {0x12, 0x12}, Kind::Fixed},          {"Key Del", {0x7F, 0x7F}, Kind::Fixed},
    {"Key Left", {0x1D, 0x1D}, Kind::Fixed},         {"Key Up", {0x1E, 0x1E}, Kind::Fixed},
    {"Key Right", {0x1C, 0x1C}, Kind::Fixed},        {"Key Down", {0x1F, 0x1F}, Kind::Fixed},
    {"Key Home", {0x0B, 0x0C}, Kind::Fixed},         {"Key Keypad 0", {0x30, 0x30}, Kind::Fixed},
    {"Key Keypad 1", {0x31, 0x31}, Kind::Fixed},     {"Key Keypad 2", {0x32, 0x32}, Kind::Fixed},
    {"Key Keypad 3", {0x33, 0x33}, Kind::Fixed},     {"Key Keypad 4", {0x34, 0x34}, Kind::Fixed},
    {"Key Keypad 5", {0x35, 0x35}, Kind::Fixed},     {"Key Keypad 6", {0x36, 0x36}, Kind::Fixed},
    {"Key Keypad 7", {0x37, 0x37}, Kind::Fixed},     {"Key Keypad 8", {0x38, 0x38}, Kind::Fixed},
    {"Key Keypad 9", {0x39, 0x39}, Kind::Fixed},     {"Key Keypad -", {0x2D, 0x2D}, Kind::Fixed},
    {"Key Keypad +", {0x2B, 0x2B}, Kind::Fixed},     {"Key Keypad .", {0x2E, 0x2E}, Kind::Fixed},
    {"Key Keypad Enter", {0x0D, 0x0D}, Kind::Fixed}, {"Key F1", {0x00, 0x00}, Kind::Function},
    {"Key F2", {0x01, 0x01}, Kind::Function},        {"Key F3", {0x02, 0x02}, Kind::Function},
    {"Key F4", {0x03, 0x03}, Kind::Function},        {"Key F5", {0x04, 0x04}, Kind::Function},
}};

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

Keyboard::Keyboard(const MatrixKeyboard& keys) : keys_(keys) {
  for (std::size_t key = 0; key < kKeyCount; ++key) {
    indices_[key] = keys.key_index(kKeys[key].control);
  }
  shift_ = keys.key_index("Key Shift");
  control_ = keys.key_index("Key Ctrl");
  caps_ = keys.key_index("Key Caps Lock");
  graph_ = keys.key_index("Key Graph");
  kana_ = keys.key_index("Key Kana");
}

void Keyboard::reset() {
  greeting_ = Greeting::Code;
  held_.fill(false);
  latest_ = kNoKey;
  code_ = 0;
  new_key_ = false;
  shifted_ = false;
  caps_lock_ = false;
  graph_lock_ = false;
  kana_lock_ = false;
  caps_held_ = false;
  graph_held_ = false;
  kana_held_ = false;
}

void Keyboard::toggle(bool down, bool& held, bool& lock) {
  if (down && !held) {
    lock = !lock;
  }
  held = down;
}

std::uint8_t Keyboard::code_of(std::size_t key, bool shifted) const {
  const Codes& codes = kKeys[key].codes;
  if (kKeys[key].kind != Kind::Character) {
    return shifted ? codes.shifted : codes.normal;
  }
  const bool letter = codes.normal >= 'A' && codes.normal <= 'Z';
  if (keys_.pressed(control_)) {
    return letter ? static_cast<std::uint8_t>(codes.normal & kControlMask) : std::uint8_t{0};
  }
  if (graph_lock_) {
    return codes.graph;
  }
  if (kana_lock_) {
    return shifted ? codes.shifted_kana : codes.kana;
  }
  const std::uint8_t code = shifted ? codes.shifted : codes.normal;
  return letter && caps_lock_ ? static_cast<std::uint8_t>(code ^ kLetterCase) : code;
}

void Keyboard::scan() {
  toggle(keys_.pressed(caps_), caps_held_, caps_lock_);
  toggle(keys_.pressed(graph_), graph_held_, graph_lock_);
  toggle(keys_.pressed(kana_), kana_held_, kana_lock_);
  shifted_ = keys_.pressed(shift_);

  std::int32_t pressed = kNoKey;
  std::int32_t still_down = kNoKey;
  for (std::size_t key = 0; key < kKeyCount; ++key) {
    const bool down = keys_.pressed(indices_[key]);
    if (down) {
      still_down = static_cast<std::int32_t>(key);
    }
    if (down && !held_[key]) {
      pressed = static_cast<std::int32_t>(key);
    }
    held_[key] = down;
  }
  if (pressed != kNoKey) {
    const std::uint8_t code = code_of(static_cast<std::size_t>(pressed), shifted_);
    if (code == 0 && kKeys[static_cast<std::size_t>(pressed)].kind != Kind::Function) {
      return; // a key without a character in this shift
    }
    latest_ = pressed;
    code_ = code;
    new_key_ = true;
  } else if (latest_ != kNoKey && !held_[static_cast<std::size_t>(latest_)]) {
    // The key was let go: another that is still down counts again, for games that watch the port, but isn't new.
    latest_ = still_down;
    if (latest_ != kNoKey) {
      code_ = code_of(static_cast<std::size_t>(latest_), shifted_);
    }
  }
}

std::uint8_t Keyboard::read_status() {
  switch (greeting_) {
  case Greeting::Code:
    return kNewKey;
  case Greeting::FirstStatus:
    greeting_ = Greeting::SecondStatus;
    return kNewKey;
  case Greeting::SecondStatus:
    greeting_ = Greeting::Done;
    return 0;
  case Greeting::Done:
    break;
  }
  std::uint8_t status = shifted_ ? kShiftHeld : std::uint8_t{0};
  if (new_key_) {
    status |= kNewKey;
  }
  if (latest_ == kNoKey) {
    status |= kNoKeyHeld;
  } else if (kKeys[static_cast<std::size_t>(latest_)].kind == Kind::Function) {
    status |= kFunctionKey;
  }
  return status;
}

std::uint8_t Keyboard::read_code() {
  if (greeting_ == Greeting::Code) {
    greeting_ = Greeting::FirstStatus;
    return kGreetingCode;
  }
  new_key_ = false;
  return code_;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> lit;
  if (caps_lock_) {
    lit.emplace_back("Key Caps Lock");
  }
  if (graph_lock_) {
    lit.emplace_back("Key Graph");
  }
  if (kana_lock_) {
    lit.emplace_back("Key Kana");
  }
  return lit;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("greeting", greeting_);
    archive.sync_array("held", std::span(held_));
    archive.sync("latest", latest_);
    archive.sync("code", code_);
    archive.sync("new_key", new_key_);
    archive.sync("shifted", shifted_);
    archive.sync("caps_lock", caps_lock_);
    archive.sync("graph_lock", graph_lock_);
    archive.sync("kana_lock", kana_lock_);
    archive.sync("caps_held", caps_held_);
    archive.sync("graph_held", graph_held_);
    archive.sync("kana_held", kana_held_);
  });
}

std::vector<MatrixRow> keyboard_rows() {
  return {{{gap(2.0f),
            {"Key Break", "BREAK", "", "", -1, 0, "End", 1.5f, kAccent},
            gap(1.5f),
            {"Key F1", "F1", "", "", -1, 0, "F1", 1.5f, kModifier},
            {"Key F2", "F2", "", "", -1, 0, "F2", 1.5f, kModifier},
            {"Key F3", "F3", "", "", -1, 0, "F3", 1.5f, kModifier},
            {"Key F4", "F4", "", "", -1, 0, "F4", 1.5f, kModifier},
            {"Key F5", "F5", "", "", -1, 0, "F5", 1.5f, kModifier},
            gap(1.0f),
            {"Key Hard Copy", "HARD COPY", "", "", -1, 0, "PrintScreen", 1.5f, kModifier},
            gap(1.0f),
            {"Key Ins", "INS", "", "", -1, 0, "Insert", 1.0f, kModifier},
            {"Key Up", "↑", "", "", -1, 0, "Up", 1.0f, kModifier},
            {"Key Del", "DEL", "", "", -1, 0, "Delete", 1.0f, kModifier},
            {"Key Home", "HOME", "CLS", "", -1, 0, "Home", 1.0f, kModifier}}},
          {{{"Key Esc", "ESC", "", "", -1, 0, "`", 1.0f, kModifier},
            {"Key 1", "1", "!", "ヌ", -1, 0, "1"},
            {"Key 2", "2", "\"", "フ", -1, 0, "2"},
            {"Key 3", "3", "#", "ア", -1, 0, "3"},
            {"Key 4", "4", "$", "ウ", -1, 0, "4"},
            {"Key 5", "5", "%", "エ", -1, 0, "5"},
            {"Key 6", "6", "&", "オ", -1, 0, "6"},
            {"Key 7", "7", "'", "ヤ", -1, 0, "7"},
            {"Key 8", "8", "(", "ユ", -1, 0, "8"},
            {"Key 9", "9", ")", "ヨ", -1, 0, "9"},
            {"Key 0", "0", "", "ワ", -1, 0, "0"},
            {"Key -", "-", "=", "ホ", -1, 0, "-"},
            {"Key ^", "^", "~", "ヘ", -1, 0, "="},
            {"Key Yen", "¥", "|", "ー", -1, 0, "\\"},
            {"Key BS", "⇦", "", "", -1, 0, "Backspace", 1.0f, kModifier},
            gap(1.0f),
            {"Key Left", "←", "", "", -1, 0, "Left", 1.0f, kModifier},
            {"Key Down", "↓", "", "", -1, 0, "Down", 1.0f, kModifier},
            {"Key Right", "→", "", "", -1, 0, "Right", 1.0f, kModifier},
            {"Key Erase Line", "ERASE LINE", "", "", -1, 0, "PageDown", 1.0f, kModifier}}},
          {{{"Key Tab", "TAB", "", "", -1, 0, "Tab", 1.5f, kModifier},
            {"Key Q", "Q", "", "タ", -1, 0, "Q"},
            {"Key W", "W", "", "テ", -1, 0, "W"},
            {"Key E", "E", "", "イ", -1, 0, "E"},
            {"Key R", "R", "", "ス", -1, 0, "R"},
            {"Key T", "T", "", "カ", -1, 0, "T"},
            {"Key Y", "Y", "", "ン", -1, 0, "Y"},
            {"Key U", "U", "", "ナ", -1, 0, "U"},
            {"Key I", "I", "", "ニ", -1, 0, "I"},
            {"Key O", "O", "", "ラ", -1, 0, "O"},
            {"Key P", "P", "", "セ", -1, 0, "P"},
            {"Key @", "@", "`", "゛", -1, 0, "["},
            {"Key [", "[", "{", "゜", -1, 0, "]"},
            {"Key Return", "↵", "", "", -1, 0, "Return", 1.5f, kModifier},
            gap(1.0f),
            {"Key Keypad 7", "7", "", "", -1, 0, "Keypad 7"},
            {"Key Keypad 8", "8", "", "", -1, 0, "Keypad 8"},
            {"Key Keypad 9", "9", "", "", -1, 0, "Keypad 9"},
            {"Key Keypad -", "-", "", "", -1, 0, "Keypad -"}}},
          {{{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.75f, kShift},
            {"Key A", "A", "", "チ", -1, 0, "A"},
            {"Key S", "S", "", "ト", -1, 0, "S"},
            {"Key D", "D", "", "シ", -1, 0, "D"},
            {"Key F", "F", "", "ハ", -1, 0, "F"},
            {"Key G", "G", "", "キ", -1, 0, "G"},
            {"Key H", "H", "", "ク", -1, 0, "H"},
            {"Key J", "J", "", "マ", -1, 0, "J"},
            {"Key K", "K", "", "ノ", -1, 0, "K"},
            {"Key L", "L", "", "リ", -1, 0, "L"},
            {"Key ;", ";", "+", "レ", -1, 0, ";"},
            {"Key :", ":", "*", "ケ", -1, 0, "'"},
            {"Key ]", "]", "}", "ム", -1, 0, "PageUp"},
            {"Key Return", "", "", "", -1, 0, "", 1.25f, kModifier},
            gap(1.0f),
            {"Key Keypad 4", "4", "", "", -1, 0, "Keypad 4"},
            {"Key Keypad 5", "5", "", "", -1, 0, "Keypad 5"},
            {"Key Keypad 6", "6", "", "", -1, 0, "Keypad 6"},
            {"Key Keypad +", "+", "", "", -1, 0, "Keypad +"}}},
          {{gap(0.5f),
            {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.75f, kShift},
            {"Key Z", "Z", "", "ツ", -1, 0, "Z"},
            {"Key X", "X", "", "サ", -1, 0, "X"},
            {"Key C", "C", "", "ソ", -1, 0, "C"},
            {"Key V", "V", "", "ヒ", -1, 0, "V"},
            {"Key B", "B", "", "コ", -1, 0, "B"},
            {"Key N", "N", "", "ミ", -1, 0, "N"},
            {"Key M", "M", "", "モ", -1, 0, "M"},
            {"Key ,", ",", "<", "ネ", -1, 0, ","},
            {"Key .", ".", ">", "ル", -1, 0, "."},
            {"Key /", "/", "?", "メ", -1, 0, "/"},
            {"Key _", "_", "", "ロ", -1, 0, "#"},
            {"Key Shift", "SHIFT", "", "", -1, 0, "", 1.75f, kShift},
            gap(1.0f),
            {"Key Keypad 1", "1", "", "", -1, 0, "Keypad 1"},
            {"Key Keypad 2", "2", "", "", -1, 0, "Keypad 2"},
            {"Key Keypad 3", "3", "", "", -1, 0, "Keypad 3"},
            {"Key Keypad Enter", "↵", "", "", -1, 0, "Keypad Enter", 1.0f, kModifier}}},
          {{gap(1.75f),
            {"Key Caps Lock", "CAP LOCK", "", "", -1, 0, "CapsLock", 1.5f, kModifier},
            {"Key Graph", "GRAPH", "", "", -1, 0, "Left Alt", 1.0f, kModifier},
            {"Key Space", "", "", "", -1, 0, "Space", 7.75f},
            {"Key Kana", "カナ", "", "", -1, 0, "Right Alt", 1.0f, kModifier},
            gap(3.0f),
            {"Key Keypad 0", "0", "", "", -1, 0, "Keypad 0", 2.0f},
            {"Key Keypad .", ".", "", "", -1, 0, "Keypad ."},
            {"Key Keypad Enter", "", "", "", -1, 0, "", 1.0f, kModifier}}}};
}

} // namespace vitrine::cores::multi8
