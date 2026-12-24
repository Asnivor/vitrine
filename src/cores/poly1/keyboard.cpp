// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys and their contacts are on the Poly-1's keyboard circuit (Poly-1 Technical Manual); the codes are those that
// the machine's ROMs take, as listed by the Poly Preservation Project. The places of the keys beside the letters are a
// guess.

#include "cores/poly1/keyboard.h"

#include <array>
#include <string>
#include <string_view>

namespace vitrine::cores::poly1 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr std::uint8_t kLevel = 0x80; // the strobe, which is bit 7 as well as CB1

struct SymbolCode {
  const char* control;
  std::uint8_t plain;
  std::uint8_t shifted;
};
constexpr std::array<SymbolCode, 19> kSymbols = {{
    {"Key 1", '1', '!'},     {"Key 2", '2', '"'},       {"Key 3", '3', '#'},     {"Key 4", '4', '$'},
    {"Key 5", '5', '%'},     {"Key 6", '6', '&'},       {"Key 7", '7', '\''},    {"Key 8", '8', '('},
    {"Key 9", '9', ')'},     {"Key 0", '0', '0'},       {"Key -", '-', '='},     {"Key ;", ';', '+'},
    {"Key :", ':', '*'},     {"Key ,", ',', '<'},       {"Key .", '.', '>'},     {"Key /", '/', '?'},
    {"Key Space", ' ', ' '}, {"Key Enter", 0x0D, 0x0D}, {"Key EXP", 0x60, 0x40},
}};

// The others, of the Poly 1 and of the Poly 2.
struct SpecialCode {
  const char* control;
  std::array<std::uint8_t, 2> plain;
  std::array<std::uint8_t, 2> shifted;
};
constexpr std::array<SpecialCode, 22> kSpecials = {{
    {"Key @", {0x7C, 0x09}, {0x5C, 0x13}},        {"Key Insert", {0x01, 0x5B}, {0x10, 0x7B}},
    {"Key Delete", {0x02, 0x7E}, {0x04, 0x5E}},   {"Key Help", {0x7E, 0x1D}, {0x5E, 0x12}},
    {"Key Back", {0x5B, 0x7C}, {0x7B, 0x5C}},     {"Key Next", {0x5D, 0x5D}, {0x7D, 0x7D}},
    {"Key Pause", {0x1B, 0x0F}, {0x1B, 0x0E}},    {"Key Left", {0x08, 0x1F}, {0x08, 0x1F}},
    {"Key Right", {0x09, 0x11}, {0x09, 0x11}},    {"Key Up", {0x0B, 0x08}, {0x0B, 0x08}},
    {"Key Down", {0x0A, 0x0B}, {0x0A, 0x0B}},     {"Key Keypad 0", {0x5F, 0x16}, {0x5F, 0x16}},
    {"Key Keypad 1", {0x14, 0x15}, {0x14, 0x15}}, {"Key Keypad 2", {0x15, 0x18}, {0x15, 0x18}},
    {"Key Keypad 3", {0x16, 0x01}, {0x16, 0x01}}, {"Key Keypad 4", {0x17, 0x7F}, {0x17, 0x7F}},
    {"Key Keypad 5", {0x19, 0x19}, {0x19, 0x19}}, {"Key Keypad 6", {0x1A, 0x06}, {0x1A, 0x06}},
    {"Key Keypad 7", {0x7F, 0x1A}, {0x7F, 0x1A}}, {"Key Keypad 8", {0x1D, 0x0A}, {0x1D, 0x0A}},
    {"Key Keypad 9", {0x06, 0x17}, {0x06, 0x17}}, {"Key Keypad .", {'.', 0x1E}, {'.', 0x1E}},
}};

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "", -1, 0, "1"},
        {"Key 2", "2", "\"", "", -1, 0, "2"},
        {"Key 3", "3", "#", "", -1, 0, "3"},
        {"Key 4", "4", "$", "", -1, 0, "4"},
        {"Key 5", "5", "%", "", -1, 0, "5"},
        {"Key 6", "6", "&", "", -1, 0, "6"},
        {"Key 7", "7", "'", "", -1, 0, "7"},
        {"Key 8", "8", "(", "", -1, 0, "8"},
        {"Key 9", "9", ")", "", -1, 0, "9"},
        {"Key 0", "0", "", "", -1, 0, "0"},
        {"Key -", "-", "=", "", -1, 0, "-"},
        {"Key EXP", "EXP", "\xE2\x80\x96", "", -1, 0, "="},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Back", "BACK", "EXIT", "", -1, 0, "Page Up", 1.2f, kModifier},
        {"Key Next", "NEXT", "REPEAT", "", -1, 0, "Page Down", 1.2f, kModifier},
        {"Key Help", "HELP", "CALC", "", -1, 0, "Home", 1.2f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Keypad 7", "7", "", "", -1, 0, "Keypad 7"},
        {"Key Keypad 8", "8", "", "", -1, 0, "Keypad 8"},
        {"Key Keypad 9", "9", "", "", -1, 0, "Keypad 9"}},
       0.5f},
      {{{"Key Q", "Q", "", "", -1, 0, "Q"},
        {"Key W", "W", "", "", -1, 0, "W"},
        {"Key E", "E", "", "", -1, 0, "E"},
        {"Key R", "R", "", "", -1, 0, "R"},
        {"Key T", "T", "", "", -1, 0, "T"},
        {"Key Y", "Y", "", "", -1, 0, "Y"},
        {"Key U", "U", "", "", -1, 0, "U"},
        {"Key I", "I", "", "", -1, 0, "I"},
        {"Key O", "O", "", "", -1, 0, "O"},
        {"Key P", "P", "", "", -1, 0, "P"},
        {"Key @", "@", "\xC2\xA3", "", -1, 0, "["},
        {"Key Pause", "PAUSE", "", "", -1, 0, "Pause, End", 1.2f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Insert", "INS CHAR", "LINE", "", -1, 0, "Insert", 1.2f, kModifier},
        {"Key Delete", "DEL CHAR", "LINE", "", -1, 0, "Delete, Backspace", 1.2f, kModifier},
        {"Key Up", "\xE2\x86\x91", "", "", -1, 0, "Up", 1.2f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Keypad 4", "4", "", "", -1, 0, "Keypad 4"},
        {"Key Keypad 5", "5", "", "", -1, 0, "Keypad 5"},
        {"Key Keypad 6", "6", "", "", -1, 0, "Keypad 6"}},
       0.8f},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "Caps Lock", 1.0f, kModifier},
        {"Key A", "A", "", "", -1, 0, "A"},
        {"Key S", "S", "", "", -1, 0, "S"},
        {"Key D", "D", "", "", -1, 0, "D"},
        {"Key F", "F", "", "", -1, 0, "F"},
        {"Key G", "G", "", "", -1, 0, "G"},
        {"Key H", "H", "", "", -1, 0, "H"},
        {"Key J", "J", "", "", -1, 0, "J"},
        {"Key K", "K", "", "", -1, 0, "K"},
        {"Key L", "L", "", "", -1, 0, "L"},
        {"Key ;", ";", "+", "", -1, 0, ";"},
        {"Key :", ":", "*", "", -1, 0, "'"},
        {"Key Enter", "ENTER", "", "", -1, 0, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "\xE2\x86\x90", "", "", -1, 0, "Left", 1.2f, kModifier},
        {"Key Down", "\xE2\x86\x93", "", "", -1, 0, "Down", 1.2f, kModifier},
        {"Key Right", "\xE2\x86\x92", "", "", -1, 0, "Right", 1.2f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Keypad 1", "1", "", "", -1, 0, "Keypad 1"},
        {"Key Keypad 2", "2", "", "", -1, 0, "Keypad 2"},
        {"Key Keypad 3", "3", "", "", -1, 0, "Keypad 3"}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.5f, MatrixKey::kShift},
        {"Key Z", "Z", "", "", -1, 0, "Z"},
        {"Key X", "X", "", "", -1, 0, "X"},
        {"Key C", "C", "", "", -1, 0, "C"},
        {"Key V", "V", "", "", -1, 0, "V"},
        {"Key B", "B", "", "", -1, 0, "B"},
        {"Key N", "N", "", "", -1, 0, "N"},
        {"Key M", "M", "", "", -1, 0, "M"},
        {"Key ,", ",", "<", "", -1, 0, ","},
        {"Key .", ".", ">", "", -1, 0, "."},
        {"Key /", "/", "?", "", -1, 0, "/"},
        {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.5f, MatrixKey::kShift},
        {"", "", "", "", -1, 0, "", 6.2f},
        {"Key Keypad 0", "0", "", "", -1, 0, "Keypad 0", 2.0f},
        {"Key Keypad .", ".", "", "", -1, 0, "Keypad ."}},
       0.0f},
      {{{"Key Space", "", "", "", -1, 0, "Space", 7.0f}}, 3.0f}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool second_model)
    : keys_(controller, keyboard_rows()), shift_(keys_.key_index("Key Shift")),
      caps_lock_(keys_.key_index("Key Caps Lock")) {
  for (char letter = 'A'; letter <= 'Z'; ++letter) {
    const auto capital = static_cast<std::uint8_t>(letter);
    codes_.push_back(
        {keys_.key_index("Key " + std::string(1, letter)), static_cast<std::uint8_t>(capital | 0x20), capital});
  }
  for (const SymbolCode& symbol : kSymbols) {
    codes_.push_back({keys_.key_index(symbol.control), symbol.plain, symbol.shifted});
  }
  const std::size_t model = second_model ? 1 : 0;
  for (const SpecialCode& special : kSpecials) {
    codes_.push_back({keys_.key_index(special.control), special.plain[model], special.shifted[model]});
  }
}

void Keyboard::release(devices::Mc6821& port) {
  held_ = kNone;
  port.input_b = static_cast<std::uint8_t>(port.input_b & ~kLevel);
  port.set_cb1(false);
}

void Keyboard::sample(const emu::InputFrame& input, devices::Mc6821& port) {
  keys_.sample(input);
  const bool caps = keys_.pressed(caps_lock_);
  caps_ = caps_ != (caps && !caps_held_);
  caps_held_ = caps;
  if (held_ != kNone && !keys_.pressed(codes_[static_cast<std::size_t>(held_)].key)) {
    release(port);
    return; // the encoder's next code comes a scan later
  }
  if (held_ != kNone) {
    return;
  }
  for (std::size_t index = 0; index < codes_.size(); ++index) {
    const Code& code = codes_[index];
    if (!keys_.pressed(code.key)) {
      continue;
    }
    held_ = static_cast<int>(index);
    const bool letter = code.shifted >= 'A' && code.shifted <= 'Z' && code.plain == (code.shifted | 0x20);
    const bool shifted = keys_.pressed(shift_) || (letter && caps_);
    port.input_b = static_cast<std::uint8_t>((shifted ? code.shifted : code.plain) | kLevel);
    port.set_cb1(true);
    return;
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("caps", caps_);
    archive.sync("caps_held", caps_held_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores::poly1
