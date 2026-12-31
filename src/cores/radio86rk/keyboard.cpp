// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/radio86rk/keyboard.h"

#include <cstring>
#include <string>

namespace vitrine::cores::radio86rk {
namespace {

using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

struct KeyInfo {
  const char* control;
  const char* label;
  const char* shifted;
  const char* cyrillic;
  bool special;
  bool modifier;
  float width;
};

// The legends of the keys, including the Cyrillic (JCUKEN) legends on the Latin keytops.
constexpr KeyInfo kKeys[] = {
    // ---- special keys ----
    {"Key Esc", "ESC", "", "", true, false, 1.0f},
    {"Key F1", "F1", "", "", true, true, 1.0f},
    {"Key F2", "F2", "", "", true, true, 1.0f},
    {"Key F3", "F3", "", "", true, true, 1.0f},
    {"Key F4", "F4", "", "", true, true, 1.0f},
    {"Key F5", "F5", "", "", true, true, 1.0f},
    {"Key F6", "F6", "", "", true, true, 1.0f},
    {"Key Home", "HOME", "", "", true, false, 1.0f},
    {"Key Ins", "INS", "", "", true, false, 1.0f},
    {"Key End", "END", "", "", true, false, 1.0f},
    {"Key Del", "DEL", "", "", true, false, 1.0f},
    {"Key PgUp", "PGUP", "", "", true, false, 1.0f},
    {"Key PgDn", "PGDN", "", "", true, false, 1.0f},
    {"Key Tab", "TAB", "", "", true, false, 1.5f},
    {"Key Enter", "ENTER", "", "", true, false, 1.5f},
    {"Key Back", "BACK", "", "", true, false, 1.5f},
    {"Key Left", "\xE2\x86\x90", "", "", true, false, 1.0f},
    {"Key Up", "\xE2\x86\x91", "", "", true, false, 1.0f},
    {"Key Right", "\xE2\x86\x92", "", "", true, false, 1.0f},
    {"Key Down", "\xE2\x86\x93", "", "", true, false, 1.0f},
    {"Key Center", "CENTER", "", "", true, false, 1.25f},
    {"Key Space", "SPACE", "", "", true, false, 6.0f},
    {"Key Shift", "SHIFT", "", "", true, true, 1.5f},
    {"Key Ctrl", "CTRL", "", "", true, true, 1.25f},
    {"Key Rus/Lat", "РУС/ЛАТ", "", "", true, true, 1.5f},
    // ---- digits and punctuation ----
    {"Key 0", "0", "", "", false, false, 1.0f},
    {"Key 1", "1", "!", "", false, false, 1.0f},
    {"Key 2", "2", "\"", "", false, false, 1.0f},
    {"Key 3", "3", "#", "", false, false, 1.0f},
    {"Key 4", "4", "¤", "", false, false, 1.0f},
    {"Key 5", "5", "%", "", false, false, 1.0f},
    {"Key 6", "6", "&", "", false, false, 1.0f},
    {"Key 7", "7", "'", "", false, false, 1.0f},
    {"Key 8", "8", "(", "", false, false, 1.0f},
    {"Key 9", "9", ")", "", false, false, 1.0f},
    {"Key Minus", "-", "=", "", false, false, 1.0f},
    {"Key Colon", ":", "*", "Ж", false, false, 1.0f},
    {"Key Semicolon", ";", "+", "Э", false, false, 1.0f},
    {"Key Comma", ",", "<", "Б", false, false, 1.0f},
    {"Key Period", ".", ">", "Ю", false, false, 1.0f},
    {"Key Slash", "/", "?", ".", false, false, 1.0f},
    {"Key At", "@", "", "Ё", false, false, 1.0f},
    {"Key LeftBracket", "[", "", "Х", false, false, 1.0f},
    {"Key Backslash", "\\", "", "", false, false, 1.0f},
    {"Key RightBracket", "]", "", "Ъ", false, false, 1.0f},
    {"Key Caret", "^", "", "", false, false, 1.0f},
    {"Key Tilde", "~", "", "", false, false, 1.0f},
    // ---- Latin keys and their Cyrillic legends ----
    {"Key A", "A", "", "Ф", false, false, 1.0f},
    {"Key B", "B", "", "И", false, false, 1.0f},
    {"Key C", "C", "", "С", false, false, 1.0f},
    {"Key D", "D", "", "В", false, false, 1.0f},
    {"Key E", "E", "", "У", false, false, 1.0f},
    {"Key F", "F", "", "А", false, false, 1.0f},
    {"Key G", "G", "", "П", false, false, 1.0f},
    {"Key H", "H", "", "Р", false, false, 1.0f},
    {"Key I", "I", "", "Ш", false, false, 1.0f},
    {"Key J", "J", "", "О", false, false, 1.0f},
    {"Key K", "K", "", "Л", false, false, 1.0f},
    {"Key L", "L", "", "Д", false, false, 1.0f},
    {"Key M", "M", "", "Ь", false, false, 1.0f},
    {"Key N", "N", "", "Т", false, false, 1.0f},
    {"Key O", "O", "", "Щ", false, false, 1.0f},
    {"Key P", "P", "", "З", false, false, 1.0f},
    {"Key Q", "Q", "", "Й", false, false, 1.0f},
    {"Key R", "R", "", "К", false, false, 1.0f},
    {"Key S", "S", "", "Ы", false, false, 1.0f},
    {"Key T", "T", "", "Е", false, false, 1.0f},
    {"Key U", "U", "", "Г", false, false, 1.0f},
    {"Key V", "V", "", "М", false, false, 1.0f},
    {"Key W", "W", "", "Ц", false, false, 1.0f},
    {"Key X", "X", "", "Ч", false, false, 1.0f},
    {"Key Y", "Y", "", "Н", false, false, 1.0f},
    {"Key Z", "Z", "", "Я", false, false, 1.0f},
};

const KeyInfo* find_key(const char* control) {
  for (const auto& info : kKeys) {
    if (std::strcmp(info.control, control) == 0) {
      return &info;
    }
  }
  return nullptr;
}

KeyCap key_cap(const char* control, float width_override = 0.0f, bool gap = false) {
  KeyCap cap;
  if (gap) {
    cap.width = width_override;
    return cap;
  }
  const KeyInfo* info = find_key(control);
  if (info == nullptr) {
    cap.control = control;
    cap.label = control;
    return cap;
  }
  cap.control = info->control;
  cap.label = info->label;
  cap.alt = info->shifted[0] != '\0' ? info->shifted : info->cyrillic;
  cap.width = width_override > 0.0f ? width_override : info->width;
  cap.modifier = info->modifier;
  cap.sticky = info->modifier && (std::strcmp(info->control, "Key Shift") == 0 ||
                                  std::strcmp(info->control, "Key Ctrl") == 0 ||
                                  std::strcmp(info->control, "Key Rus/Lat") == 0);
  if (!info->special) {
    cap.legends.push_back({Place::Main, info->label});
    if (info->shifted[0] != '\0') {
      cap.legends.push_back({Place::Top, info->shifted});
    }
    if (info->cyrillic[0] != '\0') {
      cap.legends.push_back({Place::TopRight, info->cyrillic});
    }
  }
  return cap;
}

constexpr const char* kRadio86Matrix[8][8] = {
    {"Key Home", "Key Ins", "Key Esc", "Key F1", "Key F2", "Key F3", "Key F4", "Key F5"},
    {"Key Tab", "Key End", "Key Enter", "Key Back", "Key Left", "Key Up", "Key Right", "Key Down"},
    {"Key 0", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7"},
    {"Key 8", "Key 9", "Key Colon", "Key Semicolon", "Key Comma", "Key Minus", "Key Period", "Key Slash"},
    {"Key At", "Key A", "Key B", "Key C", "Key D", "Key E", "Key F", "Key G"},
    {"Key H", "Key I", "Key J", "Key K", "Key L", "Key M", "Key N", "Key O"},
    {"Key P", "Key Q", "Key R", "Key S", "Key T", "Key U", "Key V", "Key W"},
    {"Key X", "Key Y", "Key Z", "Key LeftBracket", "Key Backslash", "Key RightBracket", "Key Caret", "Key Space"},
};

constexpr const char* kMikroshaMatrix[8][8] = {
    {"Key Space", "Key Up", "Key 0", "Key 8", "Key At", "Key H", "Key P", "Key X"},
    {"Key Esc", "Key Down", "Key 1", "Key 9", "Key A", "Key I", "Key Q", "Key Y"},
    {"Key Tab", "Key Home", "Key 2", "Key Colon", "Key B", "Key J", "Key R", "Key Z"},
    {"Key Del", "Key F1", "Key 3", "Key Semicolon", "Key C", "Key K", "Key S", "Key LeftBracket"},
    {"Key Enter", "Key PgUp", "Key 4", "Key Comma", "Key D", "Key L", "Key T", "Key Backslash"},
    {"Key Ins", "Key End", "Key 5", "Key Minus", "Key E", "Key M", "Key U", "Key RightBracket"},
    {"Key Left", "Key Center", "Key 6", "Key Period", "Key F", "Key N", "Key V", "Key Tilde"},
    {"Key Right", "Key PgDn", "Key 7", "Key Slash", "Key G", "Key O", "Key W", "Key Back"},
};

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Layout layout) : layout_(layout) {
  const auto* matrix = layout_ == Layout::Mikrosha ? kMikroshaMatrix : kRadio86Matrix;
  for (int line = 0; line < 8; ++line) {
    for (int bit = 0; bit < 8; ++bit) {
      const int button = static_cast<int>(controller.add_button(matrix[line][bit], "Keyboard"));
      keys_.push_back({button, line, bit});
    }
  }
  shift_button_ = static_cast<int>(controller.add_button("Key Shift", "Keyboard"));
  ctrl_button_ = static_cast<int>(controller.add_button("Key Ctrl", "Keyboard"));
  ruslat_button_ = static_cast<int>(controller.add_button("Key Rus/Lat", "Keyboard"));
  lines_.fill(0xFF);
}

void Keyboard::sample(const emu::InputFrame& input) {
  lines_.fill(0xFF);
  for (const auto& key : keys_) {
    if (key.button >= 0 && input.pressed(static_cast<std::size_t>(key.button))) {
      lines_[static_cast<std::size_t>(key.line)] &= static_cast<std::uint8_t>(~(1u << key.bit));
    }
  }
  shift_ = shift_button_ >= 0 && input.pressed(static_cast<std::size_t>(shift_button_));
  ctrl_ = ctrl_button_ >= 0 && input.pressed(static_cast<std::size_t>(ctrl_button_));
  ruslat_ = ruslat_button_ >= 0 && input.pressed(static_cast<std::size_t>(ruslat_button_));
}

std::uint8_t Keyboard::read(std::uint8_t mask) const {
  std::uint8_t result = 0xFF;
  for (int line = 0; line < 8; ++line) {
    if (((mask >> line) & 1) != 0) {
      result &= lines_[static_cast<std::size_t>(line)];
    }
  }
  return result;
}

std::uint8_t Keyboard::port_c_pins(bool tape_high) const {
  std::uint8_t value = 0xFF;
  if (layout_ == Layout::Mikrosha) {
    if (ruslat_) {
      value &= static_cast<std::uint8_t>(~0x20);
    }
    if (ctrl_) {
      value &= static_cast<std::uint8_t>(~0x40);
    }
    if (shift_) {
      value &= static_cast<std::uint8_t>(~0x80);
    }
  } else {
    if (shift_) {
      value &= static_cast<std::uint8_t>(~0x20);
    }
    if (ctrl_) {
      value &= static_cast<std::uint8_t>(~0x40);
    }
    if (ruslat_) {
      value &= static_cast<std::uint8_t>(~0x80);
    }
  }
  if (!tape_high) {
    value &= static_cast<std::uint8_t>(~0x10);
  }
  return value;
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  std::vector<emu::KeyboardRow> rows;
  const auto add = [](emu::KeyboardRow& row, const char* control) { row.keys.push_back(key_cap(control)); };
  const auto gap = [](emu::KeyboardRow& row, float width) { row.keys.push_back(key_cap("", width, true)); };

  if (layout_ == Layout::Radio86) {
    // The Radio-86RK's rows: function/editing row, then the digits and the three JCUKEN rows.
    auto& r0 = rows.emplace_back();
    add(r0, "Key Esc");
    gap(r0, 0.5f);
    add(r0, "Key F1");
    add(r0, "Key F2");
    add(r0, "Key F3");
    add(r0, "Key F4");
    add(r0, "Key F5");
    gap(r0, 0.5f);
    add(r0, "Key Ins");
    add(r0, "Key Home");
    add(r0, "Key End");

    auto& r1 = rows.emplace_back();
    add(r1, "Key Tab");
    for (const char* digit : {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0"}) {
      add(r1, digit);
    }
    add(r1, "Key Minus");
    add(r1, "Key Back");

    auto& r2 = rows.emplace_back();
    add(r2, "Key Ctrl");
    for (const char* letter : {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P"}) {
      add(r2, letter);
    }
    add(r2, "Key LeftBracket");
    add(r2, "Key RightBracket");
    add(r2, "Key Enter");

    auto& r3 = rows.emplace_back();
    for (const char* letter : {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L"}) {
      add(r3, letter);
    }
    add(r3, "Key Colon");
    add(r3, "Key Semicolon");
    add(r3, "Key At");

    auto& r4 = rows.emplace_back();
    add(r4, "Key Shift");
    for (const char* letter : {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M"}) {
      add(r4, letter);
    }
    for (const char* punctuation : {"Key Comma", "Key Period", "Key Slash", "Key Backslash"}) {
      add(r4, punctuation);
    }
    r4.keys.push_back(key_cap("Key Shift", 1.5f));

    auto& r5 = rows.emplace_back();
    add(r5, "Key Rus/Lat");
    add(r5, "Key Space");
    add(r5, "Key Caret");
    add(r5, "Key Left");
    add(r5, "Key Up");
    add(r5, "Key Down");
    add(r5, "Key Right");
    return rows;
  }

  // Mikrosha's rows: its editing/function row and the same JCUKEN letter arrangement.
  auto& r0 = rows.emplace_back();
  for (const char* key : {"Key Esc", "Key F1", "Key Ins", "Key Home", "Key PgUp", "Key End", "Key PgDn", "Key Del"}) {
    add(r0, key);
  }
  auto& r1 = rows.emplace_back();
  add(r1, "Key Tab");
  for (const char* digit : {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0"}) {
    add(r1, digit);
  }
  add(r1, "Key Minus");
  add(r1, "Key Backslash");
  add(r1, "Key Back");

  auto& r2 = rows.emplace_back();
  add(r2, "Key Ctrl");
  for (const char* letter : {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P"}) {
    add(r2, letter);
  }
  add(r2, "Key LeftBracket");
  add(r2, "Key RightBracket");
  add(r2, "Key Enter");

  auto& r3 = rows.emplace_back();
  for (const char* letter : {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L"}) {
    add(r3, letter);
  }
  add(r3, "Key Colon");
  add(r3, "Key Semicolon");
  add(r3, "Key At");

  auto& r4 = rows.emplace_back();
  add(r4, "Key Shift");
  for (const char* letter : {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M"}) {
    add(r4, letter);
  }
  for (const char* punctuation : {"Key Comma", "Key Period", "Key Slash", "Key Tilde"}) {
    add(r4, punctuation);
  }
  r4.keys.push_back(key_cap("Key Shift", 1.5f));

  auto& r5 = rows.emplace_back();
  add(r5, "Key Rus/Lat");
  add(r5, "Key Space");
  add(r5, "Key Center");
  add(r5, "Key Left");
  add(r5, "Key Up");
  add(r5, "Key Down");
  add(r5, "Key Right");
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> out{
      {"Key F1", "F1"},
      {"Key F2", "F2"},
      {"Key F3", "F3"},
      {"Key F4", "F4"},
      {"Key F5", "F5"},
      {"Key Center", "Keypad 5"},
      {"Key Enter", "Return"},
      {"Key Space", "Space"},
      {"Key Back", "Backspace"},
      {"Key Tab", "Tab"},
      {"Key Esc", "Escape"},
      {"Key Ins", "Insert"},
      {"Key Home", "Home"},
      {"Key End", "End"},
      {"Key Del", "Delete"},
      {"Key PgUp", "PageUp"},
      {"Key PgDn", "PageDown"},
      {"Key Left", "Left"},
      {"Key Up", "Up"},
      {"Key Right", "Right"},
      {"Key Down", "Down"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key Ctrl", "Left Ctrl, Right Ctrl"},
      {"Key Rus/Lat", "Left Alt, Right Alt"},
      {"Key Minus", "-"},
      {"Key Colon", ";"},
      {"Key Semicolon", "'"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key At", "`"},
      {"Key LeftBracket", "["},
      {"Key Backslash", "\\"},
      {"Key RightBracket", "]"},
      {"Key Caret", "="},
      {"Key Tilde", "="},
  };
  for (char c = 'A'; c <= 'Z'; ++c) {
    out[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = '0'; c <= '9'; ++c) {
    out[std::string("Key ") + c] = std::string(1, c);
  }
  return out;
}

} // namespace vitrine::cores::radio86rk
