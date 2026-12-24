// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The rows and legends are the machine's, from photographs. The codes of the keys that aren't ASCII are those SOLOS
// answers to, as MAME's driver sends them (src/mame/skeleton/ptcsol.cpp, BSD-3-Clause, Robbbert).

#include "cores/sol20/keyboard.h"

#include <bit>
#include <span>

namespace vitrine::cores::sol20 {
namespace {

constexpr int kKeysPerLine = 32;
constexpr int kRepeatFrames = 4; // about fifteen a second

constexpr std::uint8_t kPlain = MatrixKey::kPlain;
constexpr std::uint8_t kModifier = MatrixKey::kModifier;
constexpr std::uint8_t kAccent = MatrixKey::kAccent;
constexpr std::uint8_t kShift = MatrixKey::kShift;

struct Key {
  const char* control;
  const char* label;
  const char* shifted_label;
  int code; // -1 for a key that sends nothing
  int shifted_code;
  const char* host;
  float width = 1.0f;
  std::uint8_t look = kPlain;
};
struct Row {
  std::vector<Key> keys;
  float indent = 0.0f;
};

constexpr int kNone = -1;

Key letter(const char* control, const char* label) {
  return {control, label, "", label[0] + 0x20, label[0], label};
}
Key both(const char* control, const char* label, int code, const char* host, float width, std::uint8_t look) {
  return {control, label, "", code, code, host, width, look};
}
Key silent(const char* control, const char* label, const char* host, float width, std::uint8_t look) {
  return {control, label, "", kNone, kNone, host, width, look};
}
Key gap(float width) { return {"", "", "", kNone, kNone, "", width}; }

const std::vector<Row>& rows() {
  static const std::vector<Row> kRows = {
      {{both("Key Escape", "ESCAPE", 0x1B, "Escape", 1.5f, kModifier),
        {"Key 1", "1", "!", '1', '!', "1"},
        {"Key 2", "2", "\"", '2', '"', "2"},
        {"Key 3", "3", "#", '3', '#', "3"},
        {"Key 4", "4", "$", '4', '$', "4"},
        {"Key 5", "5", "%", '5', '%', "5"},
        {"Key 6", "6", "&", '6', '&', "6"},
        {"Key 7", "7", "'", '7', '\'', "7"},
        {"Key 8", "8", "(", '8', '(', "8"},
        {"Key 9", "9", ")", '9', ')', "9"},
        {"Key 0", "0", "", '0', '0', "0"},
        {"Key -", "-", "=", '-', '=', "-"},
        {"Key ^", "^", "~", '^', '~', "="},
        {"Key [", "[", "{", '[', '{', "["},
        {"Key \\", "\\", "|", '\\', '|', "\\"},
        {"Key ]", "]", "}", ']', '}', "]"},
        gap(0.5f),
        both("Key Pad -", "-", '-', "Keypad -", 1.0f, kModifier),
        both("Key Pad *", "*", '*', "Keypad *", 1.0f, kModifier),
        both("Key Pad /", "÷", '/', "Keypad /", 1.0f, kModifier)}},
      {{silent("Key Break", "BREAK", "Pause", 1.0f, kAccent),
        both("Key Tab", "TAB", 0x09, "Tab", 1.0f, kModifier),
        letter("Key Q", "Q"),
        letter("Key W", "W"),
        letter("Key E", "E"),
        letter("Key R", "R"),
        letter("Key T", "T"),
        letter("Key Y", "Y"),
        letter("Key U", "U"),
        letter("Key I", "I"),
        letter("Key O", "O"),
        letter("Key P", "P"),
        {"Key @", "@", "`", '@', '`', "`"},
        both("Key Return", "RETURN", 0x0D, "Return, Keypad Enter", 1.5f, kModifier),
        both("Key Line Feed", "LINE FEED", 0x0A, "End", 1.0f, kModifier),
        both("Key Load", "LOAD", 0x8C, "Insert", 1.0f, kAccent),
        gap(0.5f),
        both("Key Pad 7", "7", '7', "Keypad 7", 1.0f, kPlain),
        both("Key Pad 8", "8", '8', "Keypad 8", 1.0f, kPlain),
        both("Key Pad 9", "9", '9', "Keypad 9", 1.0f, kPlain)}},
      {{silent("Key Ctrl", "CTRL", "Left Ctrl, Right Ctrl", 1.0f, kShift),
        silent("Key Shift Lock", "SHIFT LOCK", "Caps Lock", 1.5f, kPlain),
        letter("Key A", "A"),
        letter("Key S", "S"),
        letter("Key D", "D"),
        letter("Key F", "F"),
        letter("Key G", "G"),
        letter("Key H", "H"),
        letter("Key J", "J"),
        letter("Key K", "K"),
        letter("Key L", "L"),
        {"Key ;", ";", "+", ';', '+', ";"},
        {"Key :", ":", "*", ':', '*', "'"},
        {"Key Del", "DEL", "_", 0x7F, '_', "Backspace, Delete"},
        silent("Key Repeat", "REPEAT", "Right Alt", 1.5f, kModifier),
        silent("Key Ctrl", "CTRL", "", 1.0f, kShift),
        gap(0.5f),
        both("Key Pad 4", "4", '4', "Keypad 4", 1.0f, kPlain),
        both("Key Pad 5", "5", '5', "Keypad 5", 1.0f, kPlain),
        both("Key Pad 6", "6", '6', "Keypad 6", 1.0f, kPlain)}},
      {{silent("Key Upper Case", "UPPER CASE", "Left Alt", 1.5f, kAccent),
        silent("Key Shift", "SHIFT", "Left Shift, Right Shift", 1.5f, kShift),
        letter("Key Z", "Z"),
        letter("Key X", "X"),
        letter("Key C", "C"),
        letter("Key V", "V"),
        letter("Key B", "B"),
        letter("Key N", "N"),
        letter("Key M", "M"),
        {"Key ,", ",", "<", ',', '<', ","},
        {"Key .", ".", ">", '.', '>', "."},
        {"Key /", "/", "?", '/', '?', "/"},
        silent("Key Shift", "SHIFT", "", 1.75f, kShift),
        both("Key Mode Select", "MODE SELECT", 0x80, "PageUp", 1.75f, kAccent),
        gap(0.5f),
        both("Key Pad 1", "1", '1', "Keypad 1", 1.0f, kPlain),
        both("Key Pad 2", "2", '2', "Keypad 2", 1.0f, kPlain),
        both("Key Pad 3", "3", '3', "Keypad 3", 1.0f, kPlain)}},
      {{silent("Key Local", "LOCAL", "PageDown", 1.5f, kAccent),
        both("Key Up", "↑", 0x97, "Up", 1.0f, kModifier),
        both("Key Left", "←", 0x81, "Left", 1.0f, kModifier),
        both("Key Space", "", ' ', "Space", 8.0f, kPlain),
        both("Key Right", "→", 0x93, "Right", 1.0f, kModifier),
        both("Key Down", "↓", 0x9A, "Down", 1.0f, kModifier),
        both("Key Home", "HOME CURSOR", 0x8E, "Home", 1.25f, kModifier),
        both("Key Clear", "CLEAR", 0x8B, "Keypad =", 1.25f, kModifier),
        gap(1.0f),
        both("Key Pad 0", "0", '0', "Keypad 0", 1.0f, kPlain),
        both("Key Pad .", ".", '.', "Keypad .", 1.0f, kModifier),
        both("Key Pad +", "+", '+', "Keypad +", 1.0f, kModifier)}},
  };
  return kRows;
}

struct Codes {
  std::uint8_t plain = 0;
  std::uint8_t shifted = 0;
};

// The keys that send something, in the order of the rows.
const std::vector<Codes>& codes() {
  static const std::vector<Codes> kCodes = [] {
    std::vector<Codes> list;
    for (const Row& row : rows()) {
      for (const Key& key : row.keys) {
        if (key.code >= 0) {
          list.push_back({static_cast<std::uint8_t>(key.code), static_cast<std::uint8_t>(key.shifted_code)});
        }
      }
    }
    return list;
  }();
  return kCodes;
}

std::vector<MatrixRow> matrix_rows() {
  std::vector<MatrixRow> out;
  int number = 0;
  for (const Row& row : rows()) {
    MatrixRow& drawn = out.emplace_back();
    drawn.indent = row.indent;
    for (const Key& key : row.keys) {
      MatrixKey cap{key.control, key.label, key.shifted_label, "", -1, 0, key.host, key.width, key.look};
      if (key.code >= 0) {
        cap.line = number / kKeysPerLine;
        cap.bit = number % kKeysPerLine;
        ++number;
      }
      drawn.keys.push_back(cap);
    }
  }
  return out;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, matrix_rows()), shift_(keys_.key_index("Key Shift")), control_(keys_.key_index("Key Ctrl")),
      shift_lock_key_(keys_.key_index("Key Shift Lock")), upper_case_key_(keys_.key_index("Key Upper Case")),
      local_key_(keys_.key_index("Key Local")), repeat_key_(keys_.key_index("Key Repeat")) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(matrix_rows()); }

void Keyboard::power_on(bool upper_case) {
  waiting_.fill(0);
  last_key_ = -1;
  repeat_wait_ = 0;
  shift_lock_ = false;
  upper_case_ = upper_case;
  local_ = false;
  restart_ = false;
  ready_ = false;
  code_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);

  const std::array<std::size_t, 3> latch_keys = {shift_lock_key_, upper_case_key_, local_key_};
  const std::array<bool*, 3> latches = {&shift_lock_, &upper_case_, &local_};
  const bool repeat = keys_.pressed(repeat_key_);
  restart_ = repeat && keys_.pressed(upper_case_key_);
  for (std::size_t index = 0; index < latches.size(); ++index) {
    const bool down = keys_.pressed(latch_keys[index]);
    if (down && !latches_held_[index] && !repeat) {
      *latches[index] = !*latches[index];
    }
    latches_held_[index] = down;
  }
  if (keys_.pressed(shift_)) {
    shift_lock_ = false; // as on a typewriter
  }

  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t down = keys_.line(line);
    waiting_[line] |= down & ~held_[line];
    held_[line] = down;
  }
  // One key a frame: of two pressed together the encoder sends one and then the other.
  for (std::size_t line = 0; line < kLines; ++line) {
    if (waiting_[line] != 0) {
      const auto bit = static_cast<std::size_t>(std::countr_zero(waiting_[line]));
      waiting_[line] &= waiting_[line] - 1;
      last_key_ = static_cast<int>(line * kKeysPerLine + bit);
      repeat_wait_ = kRepeatFrames;
      send(static_cast<std::size_t>(last_key_));
      return;
    }
  }
  if (last_key_ < 0) {
    return;
  }
  const auto last = static_cast<std::size_t>(last_key_);
  if (((held_[last / kKeysPerLine] >> (last % kKeysPerLine)) & 1) == 0) {
    last_key_ = -1;
    return;
  }
  if (repeat && --repeat_wait_ <= 0) {
    repeat_wait_ = kRepeatFrames;
    send(last);
  }
}

void Keyboard::send(std::size_t key) {
  constexpr std::uint8_t kControlBits = 0x1F;
  constexpr std::uint8_t kCapitalBits = 0x5F;
  constexpr std::uint8_t kDelete = 0x7F;
  const Codes& pair = codes()[key];
  std::uint8_t code = keys_.pressed(shift_) || shift_lock_ ? pair.shifted : pair.plain;
  if (upper_case_ && code >= 'a' && code <= 'z') {
    code = static_cast<std::uint8_t>(code & kCapitalBits);
  }
  if (keys_.pressed(control_) && code >= '@' && code < kDelete) {
    code = static_cast<std::uint8_t>(code & kControlBits);
  }
  code_ = code;
  ready_ = true;
}

std::vector<std::string> Keyboard::lit() const {
  std::vector<std::string> controls;
  if (shift_lock_) {
    controls.emplace_back("Key Shift Lock");
  }
  if (upper_case_) {
    controls.emplace_back("Key Upper Case");
  }
  if (local_) {
    controls.emplace_back("Key Local");
  }
  return controls;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("shift_lock_held", latches_held_[0]);
    archive.sync("upper_case_held", latches_held_[1]);
    archive.sync("local_held", latches_held_[2]);
    archive.sync("last_key", last_key_);
    archive.sync("repeat_wait", repeat_wait_);
    archive.sync("shift_lock", shift_lock_);
    archive.sync("upper_case", upper_case_);
    archive.sync("local", local_);
    archive.sync("restart", restart_);
    archive.sync("ready", ready_);
    archive.sync("code", code_);
  });
}

} // namespace vitrine::cores::sol20
