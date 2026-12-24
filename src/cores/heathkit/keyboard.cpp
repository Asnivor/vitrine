// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The rows and legends are the machine's, from photographs.

#include "cores/heathkit/keyboard.h"

#include <bit>
#include <span>

namespace vitrine::cores::heathkit {
namespace {

using Terminal = devices::H19Terminal;

constexpr int kKeysPerLine = 32;
constexpr std::uint8_t kPlain = MatrixKey::kPlain;
constexpr std::uint8_t kModifier = MatrixKey::kModifier;
constexpr std::uint8_t kAccent = MatrixKey::kAccent;
constexpr std::uint8_t kShift = MatrixKey::kShift;

MatrixKey key(const char* control, const char* label, const char* shifted, int place, const char* host, float width = 1.0f,
              std::uint8_t look = kPlain) {
  return {control, label, shifted, "", place / kKeysPerLine, place % kKeysPerLine, host, width, look};
}
MatrixKey letter(const char* control, const char* label, int place) { return key(control, label, "", place, label); }
MatrixKey word(const char* control, const char* label, int place, const char* host, float width = 1.0f) {
  return key(control, label, "", place, host, width, kModifier);
}
// One with its own wire.
MatrixKey wired(const char* control, const char* label, const char* host, float width = 1.0f,
                std::uint8_t look = kModifier) {
  return {control, label, "", "", -1, 0, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  return {
      {{wired("Key Off Line", "OFF LINE", ""),
        key("Key F1", "f1", "", Terminal::kKeyF1, "PageUp", 1.0f, kAccent),
        key("Key F2", "f2", "", Terminal::kKeyF2, "PageDown", 1.0f, kAccent),
        key("Key F3", "f3", "", Terminal::kKeyF3, "Home", 1.0f, kAccent),
        key("Key F4", "f4", "", Terminal::kKeyF4, "End", 1.0f, kAccent),
        key("Key F5", "f5", "", Terminal::kKeyF5, "Insert", 1.0f, kAccent),
        word("Key Erase", "ERASE", Terminal::kKeyErase, "Keypad /"),
        word("Key Blue", "BLUE", Terminal::kKeyBlue, "Keypad *"),
        word("Key White", "WHITE", Terminal::kKeyGray, "Keypad -"),
        word("Key Red", "RED", Terminal::kKeyRed, "Keypad Plus"),
        wired("Key Reset", "RESET", ""),
        wired("Key Break", "BREAK", "Pause")},
       1.0f},
      {{word("Key Esc", "ESC", Terminal::kKeyEscape, "Escape"),
        key("Key 1", "1", "!", Terminal::kKey1, "1"),
        key("Key 2", "2", "@", Terminal::kKey2, "2"),
        key("Key 3", "3", "#", Terminal::kKey3, "3"),
        key("Key 4", "4", "$", Terminal::kKey4, "4"),
        key("Key 5", "5", "%", Terminal::kKey5, "5"),
        key("Key 6", "6", "^", Terminal::kKey6, "6"),
        key("Key 7", "7", "&", Terminal::kKey7, "7"),
        key("Key 8", "8", "*", Terminal::kKey8, "8"),
        key("Key 9", "9", "(", Terminal::kKey9, "9"),
        key("Key 0", "0", ")", Terminal::kKey0, "0"),
        key("Key -", "-", "_", Terminal::kKeyMinus, "-"),
        key("Key =", "=", "+", Terminal::kKeyEquals, "="),
        key("Key \\", "\\", "|", Terminal::kKeyBackslash, "\\"),
        word("Key Back Space", "BACK SPACE", Terminal::kKeyBackSpace, "Backspace"),
        gap(1.75f),
        key("Key Pad 7", "7", "IC", Terminal::kKeyPad7, "Keypad 7"),
        key("Key Pad 8", "8", "↑", Terminal::kKeyPad8, "Keypad 8, Up"),
        key("Key Pad 9", "9", "DC", Terminal::kKeyPad9, "Keypad 9")}},
      {{word("Key Tab", "TAB", Terminal::kKeyTab, "Tab", 1.5f),
        letter("Key Q", "Q", Terminal::kKeyQ),
        letter("Key W", "W", Terminal::kKeyW),
        letter("Key E", "E", Terminal::kKeyE),
        letter("Key R", "R", Terminal::kKeyR),
        letter("Key T", "T", Terminal::kKeyT),
        letter("Key Y", "Y", Terminal::kKeyY),
        letter("Key U", "U", Terminal::kKeyU),
        letter("Key I", "I", Terminal::kKeyI),
        letter("Key O", "O", Terminal::kKeyO),
        letter("Key P", "P", Terminal::kKeyP),
        key("Key [", "[", "]", Terminal::kKeyBracket, "["),
        key("Key `", "`", "~", Terminal::kKeyAccent, "`"),
        word("Key Line Feed", "LINE FEED", Terminal::kKeyLineFeed, "Right Ctrl"),
        word("Key Delete", "DELETE", Terminal::kKeyDelete, "Delete"),
        gap(1.25f),
        key("Key Pad 4", "4", "←", Terminal::kKeyPad4, "Keypad 4, Left"),
        key("Key Pad 5", "5", "HOME", Terminal::kKeyPad5, "Keypad 5"),
        key("Key Pad 6", "6", "→", Terminal::kKeyPad6, "Keypad 6, Right")}},
      {{wired("Key Ctrl", "CTRL", "Left Ctrl", 1.0f, kShift),
        wired("Key Caps Lock", "CAPS LOCK", "Caps Lock"),
        letter("Key A", "A", Terminal::kKeyA),
        letter("Key S", "S", Terminal::kKeyS),
        letter("Key D", "D", Terminal::kKeyD),
        letter("Key F", "F", Terminal::kKeyF),
        letter("Key G", "G", Terminal::kKeyG),
        letter("Key H", "H", Terminal::kKeyH),
        letter("Key J", "J", Terminal::kKeyJ),
        letter("Key K", "K", Terminal::kKeyK),
        letter("Key L", "L", Terminal::kKeyL),
        key("Key ;", ";", ":", Terminal::kKeySemicolon, ";"),
        key("Key '", "'", "\"", Terminal::kKeyQuote, "'"),
        key("Key {", "{", "}", Terminal::kKeyBrace, "]"),
        word("Key Return", "RETURN", Terminal::kKeyReturn, "Return", 1.75f),
        gap(1.0f),
        key("Key Pad 1", "1", "IL", Terminal::kKeyPad1, "Keypad 1"),
        key("Key Pad 2", "2", "↓", Terminal::kKeyPad2, "Keypad 2, Down"),
        key("Key Pad 3", "3", "DL", Terminal::kKeyPad3, "Keypad 3")}},
      {{word("Key Scroll", "SCROLL", Terminal::kKeyScroll, "ScrollLock"),
        wired("Key Shift", "SHIFT", "Left Shift", 1.5f, kShift),
        letter("Key Z", "Z", Terminal::kKeyZ),
        letter("Key X", "X", Terminal::kKeyX),
        letter("Key C", "C", Terminal::kKeyC),
        letter("Key V", "V", Terminal::kKeyV),
        letter("Key B", "B", Terminal::kKeyB),
        letter("Key N", "N", Terminal::kKeyN),
        letter("Key M", "M", Terminal::kKeyM),
        key("Key ,", ",", "<", Terminal::kKeyComma, ","),
        key("Key .", ".", ">", Terminal::kKeyStop, "."),
        key("Key /", "/", "?", Terminal::kKeySlash, "/"),
        wired("Key Right Shift", "SHIFT", "Right Shift", 1.5f, kShift),
        wired("Key Repeat", "REPEAT", "Right Alt"),
        gap(1.75f),
        key("Key Pad 0", "0", "", Terminal::kKeyPad0, "Keypad 0"),
        key("Key Pad .", ".", "", Terminal::kKeyPadStop, "Keypad ."),
        word("Key Pad Enter", "ENTER", Terminal::kKeyEnter, "Keypad Enter")}},
      {{key("Key Space", "", "", Terminal::kKeySpace, "Space", 9.0f)}, 3.0f},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), shift_(keys_.key_index("Key Shift")), right_shift_(keys_.key_index("Key Right Shift")),
      control_(keys_.key_index("Key Ctrl")), repeat_(keys_.key_index("Key Repeat")),
      break_(keys_.key_index("Key Break")), reset_key_(keys_.key_index("Key Reset")),
      off_line_key_(keys_.key_index("Key Off Line")), caps_lock_key_(keys_.key_index("Key Caps Lock")) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sample(const emu::InputFrame& input, devices::H19Terminal& terminal) {
  keys_.sample(input);
  const bool off_line = keys_.pressed(off_line_key_);
  const bool caps_lock = keys_.pressed(caps_lock_key_);
  off_line_ = off_line_ != (off_line && !off_line_held_);
  caps_lock_ = caps_lock_ != (caps_lock && !caps_lock_held_);
  off_line_held_ = off_line;
  caps_lock_held_ = caps_lock;
  reset_ = keys_.pressed(reset_key_) && keys_.pressed(right_shift_);

  devices::H19Terminal::Lines lines;
  lines.shift = keys_.pressed(shift_) || keys_.pressed(right_shift_);
  lines.control = keys_.pressed(control_);
  lines.caps_lock = caps_lock_;
  lines.break_key = keys_.pressed(break_);
  lines.off_line = off_line_;
  lines.repeat = keys_.pressed(repeat_);
  terminal.set_lines(lines);

  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t down = keys_.line(line);
    waiting_[line] |= down & ~held_[line];
    held_[line] = down;
  }
  if (last_key_ >= 0 && ((held_[static_cast<std::size_t>(last_key_ / kKeysPerLine)] >> (last_key_ % kKeysPerLine)) & 1) == 0) {
    last_key_ = -1;
    terminal.release();
  }
  // One key a frame: of two pressed together the encoder sends one and then the other.
  for (std::size_t line = 0; line < kLines; ++line) {
    if (waiting_[line] != 0) {
      last_key_ = static_cast<int>(line) * kKeysPerLine + std::countr_zero(waiting_[line]);
      waiting_[line] &= waiting_[line] - 1;
      terminal.press(static_cast<Terminal::Key>(last_key_));
      return;
    }
  }
}

std::vector<std::string> Keyboard::lit() const {
  std::vector<std::string> controls;
  if (off_line_) {
    controls.emplace_back("Key Off Line");
  }
  if (caps_lock_) {
    controls.emplace_back("Key Caps Lock");
  }
  return controls;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("last_key", last_key_);
    archive.sync("off_line_held", off_line_held_);
    archive.sync("caps_lock_held", caps_lock_held_);
    archive.sync("off_line", off_line_);
    archive.sync("caps_lock", caps_lock_);
    archive.sync("reset", reset_);
  });
}

} // namespace vitrine::cores::heathkit
