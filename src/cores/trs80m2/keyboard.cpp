// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The characters are from the TRSDOS Reference Manual's table of keyboard codes (page 5/3 on), and what the keys do
// from the Model II Operation Manual (page 3/5). The rows are the keyboard's own, from photographs.

#include "cores/trs80m2/keyboard.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores::trs80m2 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr int kRepeatFrames = 4; // REPEAT's "steady stream": about fifteen characters a second

struct Characters {
  std::string_view control;
  std::uint8_t plain;
  std::uint8_t shifted;
  std::uint8_t with_control;
};

// Every key that isn't a letter. The control keys and the keypad send one code whatever is held with them.
constexpr Characters kCharacters[] = {
    {"Key 1", '1', '!', '1'},
    {"Key 2", '2', '@', '2'},
    {"Key 3", '3', '#', '3'},
    {"Key 4", '4', '$', '4'},
    {"Key 5", '5', '%', '5'},
    {"Key 6", '6', '^', '~'},
    {"Key 7", '7', '&', '7'},
    {"Key 8", '8', '*', '8'},
    {"Key 9", '9', '(', '\\'},
    {"Key 0", '0', ')', '|'},
    {"Key -", '-', '_', '-'},
    {"Key =", '=', '+', '='},
    {"Key {", '{', '[', '{'},
    {"Key }", '}', ']', '}'},
    {"Key ;", ';', ':', ';'},
    {"Key '", '\'', '"', '\''},
    {"Key ,", ',', '<', ','},
    {"Key .", '.', '>', '.'},
    {"Key /", '/', '?', '/'},
    {"Key Space", ' ', ' ', ' '},
    {"Key Hold", 0x00, 0x00, 0x00},
    {"Key F1", 0x01, 0x01, 0x01},
    {"Key F2", 0x02, 0x02, 0x02},
    {"Key Break", 0x03, 0x03, 0x03},
    {"Key Backspace", 0x08, 0x08, 0x08},
    {"Key Tab", 0x09, 0x09, 0x09},
    {"Key Enter", 0x0D, 0x0D, 0x0D},
    {"Key Esc", 0x1B, 0x1B, 0x1B},
    {"Key Left", 0x1C, 0x1C, 0x1C},
    {"Key Right", 0x1D, 0x1D, 0x1D},
    {"Key Up", 0x1E, 0x1E, 0x1E},
    {"Key Down", 0x1F, 0x1F, 0x1F},
    {"Keypad 0", '0', '0', '0'},
    {"Keypad 1", '1', '1', '1'},
    {"Keypad 2", '2', '2', '2'},
    {"Keypad 3", '3', '3', '3'},
    {"Keypad 4", '4', '4', '4'},
    {"Keypad 5", '5', '5', '5'},
    {"Keypad 6", '6', '6', '6'},
    {"Keypad 7", '7', '7', '7'},
    {"Keypad 8", '8', '8', '8'},
    {"Keypad 9", '9', '9', '9'},
    {"Keypad .", '.', '.', '.'},
    {"Keypad Enter", 0x0D, 0x0D, 0x0D},
};

MatrixKey key(const char* control, const char* label, const char* shifted, const char* host, float width = 1.0f) {
  return {control, label, shifted, "", -1, 0, host, width};
}
MatrixKey dark(const char* control, const char* label, const char* host, float width = 1.0f,
               std::uint8_t look = kModifier) {
  return {control, label, "", "", -1, 0, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  constexpr float kKeypadGap = 0.5f;
  constexpr const char* kShiftKeys = "Left Shift, Right Shift";
  return {
      {{dark("Key Esc", "ESC", "`"), key("Key 1", "1", "!", "1"), key("Key 2", "2", "@", "2"),
        key("Key 3", "3", "#", "3"), key("Key 4", "4", "$", "4"), key("Key 5", "5", "%", "5"),
        key("Key 6", "6", "^", "6"), key("Key 7", "7", "&", "7"), key("Key 8", "8", "*", "8"),
        key("Key 9", "9", "(", "9"), key("Key 0", "0", ")", "0"), key("Key -", "-", "_", "-"),
        key("Key =", "=", "+", "="), dark("Key Backspace", "BACK SPACE", "Backspace"),
        dark("Key Break", "BREAK", "End"), gap(kKeypadGap), dark("Key Left", "←", "Left"),
        key("Keypad 7", "7", "", "Keypad 7"), key("Keypad 8", "8", "", "Keypad 8"),
        key("Keypad 9", "9", "", "Keypad 9"), dark("Key F1", "F1", "PageUp")}},
      {{dark("Key Tab", "TAB", "Tab", 1.5f), key("Key Q", "Q", "", "Q"), key("Key W", "W", "", "W"),
        key("Key E", "E", "", "E"), key("Key R", "R", "", "R"), key("Key T", "T", "", "T"), key("Key Y", "Y", "", "Y"),
        key("Key U", "U", "", "U"), key("Key I", "I", "", "I"), key("Key O", "O", "", "O"), key("Key P", "P", "", "P"),
        key("Key {", "{", "[", "["), key("Key }", "}", "]", "]"), dark("Key Hold", "HOLD", "Insert", 1.5f),
        gap(kKeypadGap), dark("Key Right", "→", "Right"), key("Keypad 4", "4", "", "Keypad 4"),
        key("Keypad 5", "5", "", "Keypad 5"), key("Keypad 6", "6", "", "Keypad 6"),
        dark("Key F2", "F2", "PageDown")}},
      {{dark("Key Ctrl", "CTRL", "Left Ctrl, Right Ctrl", 1.0f, kShift), dark("Key Lock", "LOCK", "Home", 0.75f),
        key("Key A", "A", "", "A"), key("Key S", "S", "", "S"), key("Key D", "D", "", "D"), key("Key F", "F", "", "F"),
        key("Key G", "G", "", "G"), key("Key H", "H", "", "H"), key("Key J", "J", "", "J"), key("Key K", "K", "", "K"),
        key("Key L", "L", "", "L"), key("Key ;", ";", ":", ";"), key("Key '", "'", "\"", "'"),
        dark("Key Enter", "ENTER", "Return", 2.25f), gap(kKeypadGap), dark("Key Up", "↑", "Up"),
        key("Keypad 1", "1", "", "Keypad 1"), key("Keypad 2", "2", "", "Keypad 2"),
        key("Keypad 3", "3", "", "Keypad 3"), dark("Keypad Enter", "ENTER", "Keypad Enter")}},
      {{dark("Key Caps", "CAPS", "CapsLock"), dark("Key Shift", "SHIFT", kShiftKeys, 1.25f, kShift),
        key("Key Z", "Z", "", "Z"), key("Key X", "X", "", "X"), key("Key C", "C", "", "C"), key("Key V", "V", "", "V"),
        key("Key B", "B", "", "B"), key("Key N", "N", "", "N"), key("Key M", "M", "", "M"),
        key("Key ,", ",", "<", ","), key("Key .", ".", ">", "."), key("Key /", "/", "?", "/"),
        dark("Key Shift", "SHIFT", kShiftKeys, 1.5f, kShift), dark("Key Repeat", "REPEAT", "Right Alt", 1.25f),
        gap(kKeypadGap), dark("Key Down", "↓", "Down"), key("Keypad 0", "0", "", "Keypad 0", 2.0f),
        key("Keypad .", ".", "", "Keypad ."), gap(1.0f)}},
      {{gap(3.25f), key("Key Space", "", "", "Space", 8.0f)}},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : keys_(controller, rows()) {
  for (const Characters& characters : kCharacters) {
    codes_.push_back(
        {keys_.key_index(characters.control), characters.plain, characters.shifted, characters.with_control});
  }
  for (char letter = 'A'; letter <= 'Z'; ++letter) {
    codes_.push_back({keys_.key_index(std::string("Key ") + letter), static_cast<std::uint8_t>(letter | 0x20),
                      static_cast<std::uint8_t>(letter), static_cast<std::uint8_t>(letter & 0x1F)});
  }
  shift_ = keys_.key_index("Key Shift");
  control_ = keys_.key_index("Key Ctrl");
  caps_ = keys_.key_index("Key Caps");
  lock_ = keys_.key_index("Key Lock");
  repeat_ = keys_.key_index("Key Repeat");
  down_.assign(codes_.size(), 0);
}

void Keyboard::reset() {
  std::fill(down_.begin(), down_.end(), std::uint8_t{0});
  caps_down_ = false;
  lock_down_ = false;
  caps_on_ = false;
  lock_on_ = false;
  last_ = -1;
  repeat_wait_ = 0;
  count_ = 0;
}

void Keyboard::send(const Code& code) {
  if (count_ == static_cast<int>(queue_.size())) {
    return;
  }
  std::uint8_t character = code.plain;
  if (keys_.pressed(control_)) {
    character = code.control;
  } else if (keys_.pressed(shift_) || lock_on_) {
    character = code.shifted;
  } else if (caps_on_ && character >= 'a' && character <= 'z') {
    character = code.shifted;
  }
  queue_[static_cast<std::size_t>(count_)] = character;
  ++count_;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const auto pressed_now = [this](std::size_t index, bool& was) {
    const bool down = keys_.pressed(index);
    const bool pressed = down && !was;
    was = down;
    return pressed;
  };
  if (pressed_now(caps_, caps_down_)) {
    caps_on_ = !caps_on_;
  }
  if (pressed_now(lock_, lock_down_)) {
    lock_on_ = !lock_on_;
  }
  for (std::size_t index = 0; index < codes_.size(); ++index) {
    const bool down = keys_.pressed(codes_[index].key);
    if (down && down_[index] == 0) {
      send(codes_[index]);
      last_ = static_cast<int>(index);
      repeat_wait_ = kRepeatFrames;
    }
    down_[index] = down ? 1 : 0;
  }
  if (last_ >= 0 && down_[static_cast<std::size_t>(last_)] == 0) {
    last_ = -1;
  }
  if (last_ >= 0 && keys_.pressed(repeat_) && --repeat_wait_ <= 0) {
    send(codes_[static_cast<std::size_t>(last_)]);
    repeat_wait_ = kRepeatFrames;
  }
}

std::uint8_t Keyboard::take() {
  const std::uint8_t character = queue_[0];
  std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
  --count_;
  return character;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> lit;
  if (caps_on_) {
    lit.emplace_back("Key Caps");
  }
  if (lock_on_) {
    lit.emplace_back("Key Lock");
  }
  return lit;
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync("caps_down", caps_down_);
    archive.sync("lock_down", lock_down_);
    archive.sync("caps_on", caps_on_);
    archive.sync("lock_on", lock_on_);
    archive.sync("last", last_);
    archive.sync("repeat_wait", repeat_wait_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("count", count_);
  });
}

} // namespace vitrine::cores::trs80m2
