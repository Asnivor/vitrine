// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/keyboard/keyboard.cpp and src/towns/townsdef/townsdef.h (the key codes and the
// answers to commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/keyboard.h"

#include "cores/fmtowns/clock.h"

#include <span>

namespace vitrine::cores::fmtowns {
namespace {

// A start bit, eight of data, parity and a stop bit.
constexpr std::int64_t kByteTime = kTicksPerSecond * 11 / 9600;

constexpr int kCtrl = 0x52;
constexpr int kShift = 0x53;

// Row by row, as the full-size keyboard has them. A code of 0 is a gap.
struct Key {
  int code;
  int row;
  const char* name;
  const char* label; // on the screen, where it isn't the name
  const char* host;
  float width;
};

constexpr Key kKeys[] = {
    {0x7C, 0, "BREAK", "", "Pause", 1},
    {0, 0, "", "", "", 0.25F},
    {0x7D, 0, "COPY", "", "PrintScreen", 1},
    {0, 0, "", "", "", 0.25F},
    {0x5D, 0, "PF1", "", "F1", 1},
    {0x5E, 0, "PF2", "", "F2", 1},
    {0x5F, 0, "PF3", "", "F3", 1},
    {0x60, 0, "PF4", "", "F4", 1},
    {0x61, 0, "PF5", "", "F5", 1},
    {0, 0, "", "", "", 0.25F},
    {0x62, 0, "PF6", "", "F6", 1},
    {0x63, 0, "PF7", "", "F7", 1},
    {0x64, 0, "PF8", "", "F8", 1},
    {0x65, 0, "PF9", "", "F9", 1},
    {0x66, 0, "PF10", "", "F10", 1},
    {0, 0, "", "", "", 0.25F},
    {0x69, 0, "PF11", "", "F11", 1},
    {0x5B, 0, "PF12", "", "F12", 1},
    {0, 0, "", "", "", 0.5F},
    {0x6B, 0, "Kanji Dictionary", "DICT", "Right Alt+Q", 1},
    {0x6C, 0, "Erase Word", "ERASE", "Right Alt+W", 1},
    {0x6D, 0, "Add Word", "ADD", "Right Alt+E", 1},
    {0, 0, "", "", "", 0.5F},
    {0x74, 0, "PF13", "", "Right Alt+3", 1},
    {0x75, 0, "PF14", "", "Right Alt+4", 1},
    {0x76, 0, "PF15", "", "Right Alt+5", 1},
    {0x77, 0, "PF16", "", "Right Alt+6", 1},

    {0x01, 1, "ESC", "", "Esc", 1},
    {0x02, 1, "1", "", "1", 1},
    {0x03, 1, "2", "", "2", 1},
    {0x04, 1, "3", "", "3", 1},
    {0x05, 1, "4", "", "4", 1},
    {0x06, 1, "5", "", "5", 1},
    {0x07, 1, "6", "", "6", 1},
    {0x08, 1, "7", "", "7", 1},
    {0x09, 1, "8", "", "8", 1},
    {0x0A, 1, "9", "", "9", 1},
    {0x0B, 1, "0", "", "0", 1},
    {0x0C, 1, "-", "", "-", 1},
    {0x0D, 1, "^", "", "=", 1},
    {0x0E, 1, "Yen", "¥", "\\", 1},
    {0x0F, 1, "BS", "BS", "Backspace", 1},
    {0, 1, "", "", "", 0.5F},
    {0x6E, 1, "Previous Line", "PREV", "PageUp", 1},
    {0x4E, 1, "HOME", "", "Home", 1},
    {0x70, 1, "Next Line", "NEXT", "PageDown", 1},
    {0, 1, "", "", "", 0.5F},
    {0x78, 1, "PF17", "", "Right Alt+7", 1},
    {0x79, 1, "PF18", "", "Right Alt+8", 1},
    {0x7A, 1, "PF19", "", "Right Alt+9", 1},
    {0x7B, 1, "PF20", "", "Right Alt+0", 1},

    {0x10, 2, "TAB", "", "Tab", 1.5F},
    {0x11, 2, "Q", "", "Q", 1},
    {0x12, 2, "W", "", "W", 1},
    {0x13, 2, "E", "", "E", 1},
    {0x14, 2, "R", "", "R", 1},
    {0x15, 2, "T", "", "T", 1},
    {0x16, 2, "Y", "", "Y", 1},
    {0x17, 2, "U", "", "U", 1},
    {0x18, 2, "I", "", "I", 1},
    {0x19, 2, "O", "", "O", 1},
    {0x1A, 2, "P", "", "P", 1},
    {0x1B, 2, "@", "", "[", 1},
    {0x1C, 2, "[", "", "]", 1},
    {0x1D, 2, "RETURN", "", "Return", 1.5F},
    {0, 2, "", "", "", 0.5F},
    {0x71, 2, "Half Width", "HALF", "Right Alt+H", 1},
    {0x4B, 2, "Delete", "DEL", "Delete", 1},
    {0x48, 2, "Insert", "INS", "Insert", 1},
    {0, 2, "", "", "", 0.5F},
    {0x36, 2, "Keypad *", "*", "Keypad *", 1},
    {0x37, 2, "Keypad /", "/", "Keypad /", 1},
    {0x38, 2, "Keypad +", "+", "Keypad +", 1},
    {0x39, 2, "Keypad -", "-", "Keypad -", 1},

    {kCtrl, 3, "CTRL", "", "Left Ctrl", 1.75F},
    {0x1E, 3, "A", "", "A", 1},
    {0x1F, 3, "S", "", "S", 1},
    {0x20, 3, "D", "", "D", 1},
    {0x21, 3, "F", "", "F", 1},
    {0x22, 3, "G", "", "G", 1},
    {0x23, 3, "H", "", "H", 1},
    {0x24, 3, "J", "", "J", 1},
    {0x25, 3, "K", "", "K", 1},
    {0x26, 3, "L", "", "L", 1},
    {0x27, 3, ";", "", ";", 1},
    {0x28, 3, ":", "", "'", 1},
    {0x29, 3, "]", "", "`", 1},
    {0, 3, "", "", "", 1.75F},
    {0, 3, "", "", "", 1},
    {0x4D, 3, "Up", "↑", "Up", 1},
    {0, 3, "", "", "", 1.5F},
    {0x3A, 3, "Keypad 7", "7", "Keypad 7", 1},
    {0x3B, 3, "Keypad 8", "8", "Keypad 8", 1},
    {0x3C, 3, "Keypad 9", "9", "Keypad 9", 1},
    {0x3D, 3, "Keypad =", "=", "Right Ctrl", 1},

    {kShift, 4, "SHIFT", "", "Left Shift", 2.25F},
    {0x2A, 4, "Z", "", "Z", 1},
    {0x2B, 4, "X", "", "X", 1},
    {0x2C, 4, "C", "", "C", 1},
    {0x2D, 4, "V", "", "V", 1},
    {0x2E, 4, "B", "", "B", 1},
    {0x2F, 4, "N", "", "N", 1},
    {0x30, 4, "M", "", "M", 1},
    {0x31, 4, ",", "", ",", 1},
    {0x32, 4, ".", "", ".", 1},
    {0x33, 4, "/", "", "/", 1},
    {0x34, 4, "_", "\" _", "#", 1},
    {kShift, 4, "SHIFT", "", "Left Shift", 1.75F},
    {0, 4, "", "", "", 0.5F},
    {0x4F, 4, "Left", "←", "Left", 1},
    {0x50, 4, "Down", "↓", "Down", 1},
    {0x51, 4, "Right", "→", "Right", 1},
    {0, 4, "", "", "", 0.5F},
    {0x3E, 4, "Keypad 4", "4", "Keypad 4", 1},
    {0x3F, 4, "Keypad 5", "5", "Keypad 5", 1},
    {0x40, 4, "Keypad 6", "6", "Keypad 6", 1},
    {0x47, 4, "Keypad .", ".", "Keypad .", 1},

    {0, 5, "", "", "", 0.75F},
    {0x56, 5, "Hiragana", "HIRA", "Right Alt+I", 1.25F},
    {0x55, 5, "CAP", "CAP", "Caps Lock", 1.25F},
    {0x5C, 5, "ALT", "", "Left Alt", 1.25F},
    {0x35, 5, "SPACE", "", "Space", 6},
    {0x59, 5, "Kana Kanji", "KANA", "Right Alt+J", 1.25F},
    {0x5A, 5, "Katakana", "KATA", "Right Alt+K", 1.25F},
    {0x72, 5, "Cancel", "CANCEL", "Right Alt+C", 1.25F},
    {0, 5, "", "", "", 1.25F},
    {0x73, 5, "Execute", "EXEC", "End", 3},
    {0, 5, "", "", "", 0.5F},
    {0x42, 5, "Keypad 1", "1", "Keypad 1", 1},
    {0x43, 5, "Keypad 2", "2", "Keypad 2", 1},
    {0x44, 5, "Keypad 3", "3", "Keypad 3", 1},
    {0x45, 5, "Keypad RETURN", "↵", "Keypad Enter", 1},

    {0, 6, "", "", "", 5.5F},
    {0x57, 6, "No Convert", "NO CONV", "Right Alt+N", 1.5F},
    {0x58, 6, "Convert", "CONV", "Right Alt+M", 1.5F},
    {0, 6, "", "", "", 6.5F},
    {0, 6, "", "", "", 4},
    {0x46, 6, "Keypad 0", "0", "Keypad 0", 2},
    {0x4A, 6, "Keypad 000", "000", "Numlock", 1},
    {0, 6, "", "", "", 1},
};

std::string control_name(const Key& key) { return std::string("Key ") + key.name; }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  for (const Key& key : kKeys) {
    std::size_t& button = buttons_[static_cast<std::size_t>(key.code)];
    if (key.code != 0 && button == 0) {
      button = controller.add_button(control_name(key), "Keyboard") + 1;
    }
  }
}

void Keyboard::reset() {
  down_.fill(false);
  queue_head_ = 0;
  queue_count_ = 0;
  data_ = 0xFF;
  arrived_ = false;
  interrupt_enabled_ = false;
  command_ = 0;
  next_event_ = INT64_MAX;
}

void Keyboard::push(int first, int second, std::int64_t time) {
  if (queue_count_ + 2 > kQueueSize) {
    return;
  }
  for (const int value : {first, second}) {
    queue_[(queue_head_ + queue_count_) % kQueueSize] = static_cast<std::uint8_t>(value);
    ++queue_count_;
  }
  if (!arrived_ && next_event_ == INT64_MAX) {
    next_event_ = time + kByteTime;
  }
}

void Keyboard::update(const emu::InputFrame& input, std::int64_t time) {
  const auto held = [&](int code) { return input.pressed(buttons_[static_cast<std::size_t>(code)] - 1); };
  // Bit 5 says it is a JIS keyboard.
  const int shifts = 0xA0 | (held(kCtrl) ? 0x08 : 0) | (held(kShift) ? 0x04 : 0);
  for (std::size_t code = 1; code < buttons_.size(); ++code) {
    if (buttons_[code] == 0) {
      continue;
    }
    const bool down = input.pressed(buttons_[code] - 1);
    if (down != down_[code]) {
      down_[code] = down;
      push(shifts | (down ? 0 : 0x10), static_cast<int>(code), time);
    }
  }
}

void Keyboard::run_to(std::int64_t time) {
  if (time < next_event_) {
    return;
  }
  next_event_ = INT64_MAX;
  if (queue_count_ > 0) {
    data_ = queue_[queue_head_];
    queue_head_ = (queue_head_ + 1) % kQueueSize;
    --queue_count_;
    arrived_ = true;
  }
}

std::uint8_t Keyboard::read(int port, std::int64_t time) {
  switch (port) {
  case 0x600: {
    if (!arrived_) {
      return 0xFF;
    }
    arrived_ = false;
    next_event_ = queue_count_ > 0 ? time + kByteTime : INT64_MAX;
    return data_;
  }
  case 0x602: return arrived_ ? 0x01 : 0x00;
  case 0x604: return arrived_ ? 0x01 : 0x00;
  default: return 0xFF;
  }
}

// What the keyboard says of itself; all of it, or only that it is well.
void Keyboard::identify(bool whole, std::int64_t time) {
  queue_head_ = 0;
  queue_count_ = 0;
  arrived_ = false;
  next_event_ = INT64_MAX;
  push(0xB0, 0x7F, time);
  if (whole) {
    push(0xE8, 0x25, time);
  }
}

// As Tsugaru's author saw an MX with a JIS keyboard answer: A0, or A0 A1, or A1 to the data port, with everything; A1,
// or A1 A1, with the first half.
void Keyboard::write(int port, std::uint8_t value, std::int64_t time) {
  switch (port) {
  case 0x600:
    if (value == 0xA1 || value == 0xA2) {
      identify(true, time);
    }
    break;
  case 0x602:
    if (value == 0xA0 || value == 0xA1) {
      interrupt_enabled_ = false;
      identify(value == 0xA0 || command_ == 0xA0, time);
    }
    command_ = value;
    break;
  case 0x604: interrupt_enabled_ = (value & 1) != 0; break;
  default: break;
  }
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Key& key : kKeys) {
    if (key.host[0] != 0) {
      result[control_name(key)] = key.host;
    }
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  // The keys with Japanese legends are labelled in English: the interface's font has no kana or kanji.
  std::vector<emu::KeyboardRow> rows(7);
  for (const Key& key : kKeys) {
    emu::KeyCap cap;
    cap.width = key.width;
    if (key.code != 0) {
      cap.control = control_name(key);
      cap.label = key.label[0] != 0 ? key.label : key.name;
      cap.sticky = key.code == kCtrl || key.code == kShift || key.code == 0x5C;
      // The dark keys: all but the characters' and the number pad's.
      cap.modifier = key.code == 0x01 || key.code == 0x0F || key.code == 0x10 || key.code == 0x1D ||
                     key.code == 0x35 || key.code == 0x45 || (key.code >= 0x48 && key.code != 0x4A);
    }
    rows[static_cast<std::size_t>(key.row)].keys.push_back(std::move(cap));
  }
  return rows;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_count", queue_count_);
    archive.sync("data", data_);
    archive.sync("arrived", arrived_);
    archive.sync("interrupt_enabled", interrupt_enabled_);
    archive.sync("command", command_);
    archive.sync("next_event", next_event_);
  });
}

} // namespace vitrine::cores::fmtowns
