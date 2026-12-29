// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/adamnet/kb.cpp (what the processor is wired to, and the keys' places)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/compis/keyboard.h"

#include <cstddef>

namespace vitrine::cores::compis {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr int kRam = 64;
constexpr int kRows = 9;
constexpr std::size_t kSpecialRow = 9; // the four keys that are wired straight to port 2

MatrixKey key(int row, int bit, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", row, bit, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// The Swedish keyboard, its rows as in Tekniska museet's photograph of one, with each letter where it is on the host's.
// F1 to F12 are the host's own keys, so the ones here have left Alt.
std::vector<MatrixRow> rows() {
  return {{{key(3, 6, "Key Esc", "ESC", "", "End", 1.0f, kModifier),
            key(5, 5, "Key 1", "1", "!", "1"),
            key(5, 4, "Key 2", "2", "\"", "2"),
            key(5, 3, "Key 3", "3", "#", "3"),
            key(5, 2, "Key 4", "4", "$", "4"),
            key(5, 1, "Key 5", "5", "%", "5"),
            key(5, 0, "Key 6", "6", "&", "6"),
            key(5, 9, "Key 7", "7", "/", "7"),
            key(5, 8, "Key 8", "8", "(", "8"),
            key(5, 7, "Key 9", "9", ")", "9"),
            key(8, 0, "Key 0", "0", "=", "0"),
            key(6, 9, "Key +", "+", "?", "-"),
            key(8, 9, "Key ´", "´", "`", "="),
            key(6, 8, "Key Backspace", "⌫", "", "Backspace", 1.5f, kModifier),
            gap(0.5f),
            key(6, 1, "Key Inpassa", "IN- PASSA", "", "Insert", 1.0f, kModifier),
            key(6, 2, "Key Sök", "SÖK", "", "PrintScreen", 1.0f, kModifier),
            key(6, 3, "Key Utplåna", "UT- PLÅNA", "", "Delete", 1.0f, kModifier),
            gap(0.5f),
            key(6, 4, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kModifier),
            key(6, 6, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kModifier),
            key(6, 5, "Key Compis S", "COMPIS S", "", "Left Alt + 6", 1.0f, kAccent),
            gap(0.25f),
            key(6, 7, "Keypad C", "C", "", "Keypad Enter")}},
          {{key(4, 7, "Key Tab", "⇥", "", "Tab", 1.25f, kModifier),
            key(4, 6, "Key Q", "Q", "", "Q"),
            key(4, 5, "Key W", "W", "", "W"),
            key(4, 4, "Key E", "E", "", "E"),
            key(4, 3, "Key R", "R", "", "R"),
            key(4, 2, "Key T", "T", "", "T"),
            key(4, 1, "Key Y", "Y", "", "Y"),
            key(4, 0, "Key U", "U", "", "U"),
            key(4, 9, "Key I", "I", "", "I"),
            key(4, 8, "Key O", "O", "", "O"),
            key(7, 8, "Key P", "P", "", "P"),
            key(7, 9, "Key Å", "Å", "", "["),
            key(0, 0, "Key Ü", "Ü", "", "]"),
            key(7, 0, "Key Enter", "↵", "", "Return", 1.25f, kModifier),
            gap(0.5f),
            key(7, 3, "Key Start-Stop", "START STOP", "", "Pause", 1.0f, kModifier),
            key(7, 5, "Key Up", "↑", "", "Up", 1.0f, kModifier),
            key(7, 1, "Key Avbryt", "AVBRYT", "", "ScrollLock", 1.0f, kModifier),
            gap(0.5f),
            key(7, 2, "Keypad 7", "7", "", "Keypad 7"),
            key(7, 7, "Keypad 8", "8", "", "Keypad 8"),
            key(7, 4, "Keypad 9", "9", "", "Keypad 9"),
            gap(0.25f),
            key(7, 6, "Keypad ,", ",", "", "Keypad .")}},
          {{key(9, 4, "Key Caps Lock", "⇩", "", "CapsLock", 1.5f, kModifier),
            key(3, 7, "Key A", "A", "", "A"),
            key(5, 6, "Key S", "S", "", "S"),
            key(3, 5, "Key D", "D", "", "D"),
            key(3, 4, "Key F", "F", "", "F"),
            key(3, 3, "Key G", "G", "", "G"),
            key(3, 2, "Key H", "H", "", "H"),
            key(3, 1, "Key J", "J", "", "J"),
            key(3, 0, "Key K", "K", "", "K"),
            key(3, 9, "Key L", "L", "", "L"),
            key(6, 0, "Key Ö", "Ö", "", ";"),
            key(8, 8, "Key Ä", "Ä", "", "'"),
            key(1, 0, "Key '", "'", "*", "`"),
            gap(1.5f),
            key(8, 1, "Key Left", "←", "", "Left", 1.0f, kModifier),
            key(8, 2, "Key Compis +", "COMPIS +", "", "Left Alt + 7", 1.0f, kAccent),
            key(8, 3, "Key Right", "→", "", "Right", 1.0f, kModifier),
            gap(0.5f),
            key(8, 4, "Keypad 4", "4", "", "Keypad 4"),
            key(8, 6, "Keypad 5", "5", "", "Keypad 5"),
            key(8, 5, "Keypad 6", "6", "", "Keypad 6"),
            gap(0.25f),
            key(8, 7, "Keypad -", "-", "", "Keypad -")}},
          {{key(9, 6, "Key Shift", "⇧", "", "Left Shift, Right Shift", 1.0f, kShift),
            key(2, 6, "Key <", "<", ">", "\\"),
            key(2, 5, "Key Z", "Z", "", "Z"),
            key(2, 4, "Key X", "X", "", "X"),
            key(2, 3, "Key C", "C", "", "C"),
            key(2, 2, "Key V", "V", "", "V"),
            key(2, 1, "Key B", "B", "", "B"),
            key(2, 0, "Key N", "N", "", "N"),
            key(2, 9, "Key M", "M", "", "M"),
            key(2, 8, "Key ,", ",", ";", ","),
            key(0, 8, "Key .", ".", ":", "."),
            key(0, 9, "Key -", "-", "_", "/"),
            key(9, 6, "Key Shift", "⇧", "", "", 1.5f, kShift),
            gap(1.5f),
            key(0, 3, "Key TabL", "⇤", "", "PageUp", 1.0f, kModifier),
            key(0, 5, "Key Down", "↓", "", "Down", 1.0f, kModifier),
            key(0, 1, "Key TabR", "⇥", "", "PageDown", 1.0f, kModifier),
            gap(0.5f),
            key(0, 2, "Keypad 1", "1", "", "Keypad 1"),
            key(0, 7, "Keypad 2", "2", "", "Keypad 2"),
            key(0, 4, "Keypad 3", "3", "", "Keypad 3"),
            gap(0.25f),
            key(0, 6, "Keypad +", "+", "", "Keypad +")}},
          {{gap(1.0f), key(9, 5, "Key Shift Shift", "⇧⇧", "", "Right Alt", 1.5f, kShift),
            key(9, 7, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
            key(1, 7, "Key Space", "", "", "Space", 7.0f), key(9, 7, "Key Ctrl", "CTRL", "", "", 1.0f, kShift),
            key(9, 5, "Key Shift Shift", "⇧⇧", "", "", 1.5f, kShift), gap(2.0f),
            key(1, 1, "Key Compis !", "COMPIS !", "", "Left Alt + 3", 1.0f, kAccent),
            key(1, 2, "Key Compis ?", "COMPIS ?", "", "Left Alt + 4", 1.0f, kAccent),
            key(1, 3, "Key Compis |", "COMPIS |", "", "Left Alt + 5", 1.0f, kAccent), gap(0.5f),
            key(1, 4, "Keypad 0", "0", "", "Keypad 0"), key(1, 6, "Keypad 00", "00", "", "Keypad /"),
            key(1, 5, "Keypad 000", "000", "", "Keypad *")}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> rom)
    : rom_(rom.begin(), rom.end()), matrix_(controller, rows()), processor_({this}, rom_, kRam) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  bus_ = 0xFF;
  input_ = true;
  processor_.reset();
}

bool Keyboard::take_scanned() {
  const bool scanned = scanned_;
  scanned_ = false;
  return scanned;
}

// The bus's low four bits choose a row; its ten keys come in on port 1 and the two low bits of port 2.
std::uint8_t Keyboard::read_port(int port) {
  const int row = (bus_ & 15) - 1;
  const std::uint32_t down = row >= 0 && row < kRows ? matrix_.line(static_cast<std::size_t>(row)) : 0;
  scanned_ = true;
  if (port == 1) {
    return static_cast<std::uint8_t>(~down);
  }
  return static_cast<std::uint8_t>(~(down >> 8 | matrix_.line(kSpecialRow)));
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("bus", bus_);
    archive.sync("input", input_);
    processor_.sync_state(archive);
  });
}

} // namespace vitrine::cores::compis
