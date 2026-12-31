// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88_kbd.cpp (the matrix and the key codes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/keyboard.h"

#include "cores/pc88va/clock.h"

namespace vitrine::cores::pc88va {
namespace {

// The keyboard scans itself 1,200 times a second (MAME).
constexpr std::int64_t kScan = kTicksPerSecond / 1'200;
// How long a code that nobody reads is held before the next goes over it.
constexpr std::int64_t kUnread = 20 * kMillisecond;
constexpr std::int64_t kRepeatDelay = 500 * kMillisecond;
constexpr std::int64_t kRepeatPeriod = 60 * kMillisecond;

constexpr int kBreak = 0x80;
constexpr int kNone = -1;

// Port 197: bits 7 and 6 say which command it is.
constexpr int kAutoRepeat = 0x04;

constexpr int place(int row, int bit) { return row * 8 + bit; }

constexpr int kShift = place(8, 6);
constexpr int kCaps = place(10, 7);
constexpr int kKana = place(8, 5);
constexpr int kInsertDelete = place(8, 3);
constexpr int kReturn = place(1, 7);
constexpr int kBackspace = place(12, 5);
constexpr int kInsert = place(12, 6);
constexpr int kDelete = place(12, 7);
constexpr int kLeftShift = place(14, 2);
constexpr int kRightShift = place(14, 3);
constexpr int kMainReturn = place(14, 0);
constexpr int kKeypadReturn = place(14, 1);

struct Key {
  int row; // on the keyboard
  int place;
  int code; // at port 1C1; kNone where it isn't known
  const char* name;
  const char* host;
  float width;
  const char* shifted = "";
};

constexpr Key kKeyboard[] = {
    {0, place(9, 0), 0x60, "STOP", "End", 1.25F},
    {0, place(10, 4), 0x61, "COPY", "PrintScreen", 1.25F},
    {0, kNone, kNone, "", "", 0.5F},
    {0, place(9, 1), 0x62, "F1", "F1", 1.2F},
    {0, place(9, 2), 0x63, "F2", "F2", 1.2F},
    {0, place(9, 3), 0x64, "F3", "F3", 1.2F},
    {0, place(9, 4), 0x65, "F4", "F4", 1.2F},
    {0, place(9, 5), 0x66, "F5", "F5", 1.2F},
    {0, kNone, kNone, "", "", 0.5F},
    {0, place(12, 0), 0x67, "F6", "F6", 1.2F},
    {0, place(12, 1), 0x68, "F7", "F7", 1.2F},
    {0, place(12, 2), 0x69, "F8", "F8", 1.2F},
    {0, place(12, 3), 0x6A, "F9", "F9", 1.2F},
    {0, place(12, 4), 0x6B, "F10", "F10", 1.2F},
    {0, kNone, kNone, "", "", 0.25F},
    {0, place(11, 0), 0x36, "ROLL UP", "PageUp", 1.25F},
    {0, place(11, 1), 0x37, "ROLL DOWN", "PageDown", 1.25F},
    {1, place(9, 7), 0x00, "ESC", "Escape", 1},
    {1, place(6, 1), 0x01, "1", "1", 1, "!"},
    {1, place(6, 2), 0x02, "2", "2", 1, "\""},
    {1, place(6, 3), 0x03, "3", "3", 1, "#"},
    {1, place(6, 4), 0x04, "4", "4", 1, "$"},
    {1, place(6, 5), 0x05, "5", "5", 1, "%"},
    {1, place(6, 6), 0x06, "6", "6", 1, "&"},
    {1, place(6, 7), 0x07, "7", "7", 1, "'"},
    {1, place(7, 0), 0x08, "8", "8", 1, "("},
    {1, place(7, 1), 0x09, "9", "9", 1, ")"},
    {1, place(6, 0), 0x0A, "0", "0", 1},
    {1, place(5, 7), 0x0B, "-", "-", 1, "="},
    {1, place(5, 6), 0x0C, "^", "=", 1},
    {1, place(5, 4), 0x0D, "Yen", "`", 1, "|"},
    {1, kBackspace, 0x0E, "BS", "Backspace", 1},
    {1, kNone, kNone, "", "", 0.5F},
    {1, place(8, 0), 0x3E, "HOME", "Home", 1, "CLR"},
    {1, place(10, 3), 0x3F, "HELP", "Insert", 1},
    {1, place(10, 5), 0x40, "KP-", "Keypad -", 1},
    {1, place(10, 6), 0x41, "KP/", "Keypad /", 1},
    {2, place(10, 0), 0x0F, "TAB", "Tab", 1.5F},
    {2, place(4, 1), 0x10, "Q", "Q", 1},
    {2, place(4, 7), 0x11, "W", "W", 1},
    {2, place(2, 5), 0x12, "E", "E", 1},
    {2, place(4, 2), 0x13, "R", "R", 1},
    {2, place(4, 4), 0x14, "T", "T", 1},
    {2, place(5, 1), 0x15, "Y", "Y", 1},
    {2, place(4, 5), 0x16, "U", "U", 1},
    {2, place(3, 1), 0x17, "I", "I", 1},
    {2, place(3, 7), 0x18, "O", "O", 1},
    {2, place(4, 0), 0x19, "P", "P", 1},
    {2, place(2, 0), 0x1A, "@", "[", 1},
    {2, place(5, 3), 0x1B, "[", "]", 1, "{"},
    {2, kMainReturn, 0x1C, "RETURN", "Return", 1.5F},
    {2, kNone, kNone, "", "", 0.5F},
    {2, kInsert, 0x38, "INS", "Insert", 1},
    {2, kDelete, 0x39, "DEL", "Delete", 1},
    {2, kNone, kNone, "", "", 0.5F},
    {2, place(0, 7), 0x42, "KP7", "Keypad 7", 1},
    {2, place(1, 0), 0x43, "KP8", "Keypad 8", 1},
    {2, place(1, 1), 0x44, "KP9", "Keypad 9", 1},
    {2, place(1, 2), 0x45, "KP*", "Keypad *", 1},
    {3, place(8, 7), 0x74, "CTRL", "Left Ctrl", 1},
    {3, kCaps, 0x71, "CAPS", "CapsLock", 0.9F},
    {3, place(2, 1), 0x1D, "A", "A", 1},
    {3, place(4, 3), 0x1E, "S", "S", 1},
    {3, place(2, 4), 0x1F, "D", "D", 1},
    {3, place(2, 6), 0x20, "F", "F", 1},
    {3, place(2, 7), 0x21, "G", "G", 1},
    {3, place(3, 0), 0x22, "H", "H", 1},
    {3, place(3, 2), 0x23, "J", "J", 1},
    {3, place(3, 3), 0x24, "K", "K", 1},
    {3, place(3, 4), 0x25, "L", "L", 1},
    {3, place(7, 3), 0x26, ";", ";", 1, "+"},
    {3, place(7, 2), 0x27, ":", "'", 1, "*"},
    {3, place(5, 5), 0x28, "]", "\\", 1, "}"},
    {3, kNone, kNone, "", "", 1.6F},
    {3, place(8, 1), 0x3A, "Up", "Up", 2},
    {3, kNone, kNone, "", "", 0.5F},
    {3, place(0, 4), 0x46, "KP4", "Keypad 4", 1},
    {3, place(0, 5), 0x47, "KP5", "Keypad 5", 1},
    {3, place(0, 6), 0x48, "KP6", "Keypad 6", 1},
    {3, place(1, 3), 0x49, "KP+", "Keypad +", 1},
    {4, kLeftShift, 0x70, "SHIFT", "Left Shift", 2.25F},
    {4, place(5, 2), 0x29, "Z", "Z", 1},
    {4, place(5, 0), 0x2A, "X", "X", 1},
    {4, place(2, 3), 0x2B, "C", "C", 1},
    {4, place(4, 6), 0x2C, "V", "V", 1},
    {4, place(2, 2), 0x2D, "B", "B", 1},
    {4, place(3, 6), 0x2E, "N", "N", 1},
    {4, place(3, 5), 0x2F, "M", "M", 1},
    {4, place(7, 4), 0x30, ",", ",", 1, "<"},
    {4, place(7, 5), 0x31, ".", ".", 1, ">"},
    {4, place(7, 6), 0x32, "/", "/", 1, "?"},
    {4, place(7, 7), 0x33, "_", "#", 1},
    {4, kRightShift, 0x70, "RSHIFT", "Right Shift", 1.75F},
    {4, kNone, kNone, "", "", 0.5F},
    {4, place(10, 2), 0x3B, "Left", "Left", 1},
    {4, place(8, 2), 0x3C, "Right", "Right", 1},
    {4, kNone, kNone, "", "", 0.5F},
    {4, place(0, 1), 0x4A, "KP1", "Keypad 1", 1},
    {4, place(0, 2), 0x4B, "KP2", "Keypad 2", 1},
    {4, place(0, 3), 0x4C, "KP3", "Keypad 3", 1},
    {4, place(1, 4), 0x4D, "KP=", "Keypad =", 1},
    {5, kNone, kNone, "", "", 1},
    {5, kKana, 0x72, "KANA", "Right Alt", 1},
    {5, place(8, 4), 0x73, "GRPH", "Left Alt", 1},
    {5, place(13, 1), 0x51, "Kettei", "Numlock", 1.25F},
    {5, place(9, 6), 0x34, "SPACE", "Space", 5.5F},
    {5, place(13, 0), 0x35, "Henkan", "Right Ctrl", 1.25F},
    {5, place(13, 2), 0x5A, "PC", "Application", 1},
    {5, place(13, 3), kNone, "Zenkaku", "Pause", 1.25F},
    {5, kNone, kNone, "", "", 1.25F},
    {5, place(10, 1), 0x3D, "Down", "Down", 2},
    {5, kNone, kNone, "", "", 0.5F},
    {5, place(0, 0), 0x4E, "KP0", "Keypad 0", 1},
    {5, place(1, 5), 0x4F, "KP,", "Keypad +", 1},
    {5, place(1, 6), 0x50, "KP.", "Keypad .", 1},
    {5, kKeypadReturn, 0x79, "KPRETURN", "Keypad Enter", 1},
};

std::string control_name(const Key& key) { return std::string("Key ") + key.name; }

std::string legend(const std::string& name) {
  if (name == "Yen") {
    return "\u00A5";
  }
  if (name == "RSHIFT") {
    return "SHIFT";
  }
  return name.size() > 2 && name.starts_with("KP") ? name.substr(2) : name;
}

int code_of(int key_place) {
  for (const Key& key : kKeyboard) {
    if (key.place == key_place) {
      return key.code;
    }
  }
  return kNone;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  buttons_.fill(kNone);
  rows_.fill(0xFF);
  for (const Key& key : kKeyboard) {
    if (key.place != kNone) {
      buttons_[static_cast<std::size_t>(key.place)] =
          static_cast<int>(controller.add_button(control_name(key), "Keyboard"));
    }
  }
}

void Keyboard::reset(std::int64_t time) {
  queue_head_ = 0;
  queue_count_ = 0;
  code_ = 0xFF;
  taken_ = true;
  repeats_ = false;
  repeating_ = kNone;
  code_time_ = time;
  next_event_ = time + kScan;
}

void Keyboard::push(int code) {
  if (queue_count_ < kQueueSize) {
    queue_[static_cast<std::size_t>((queue_head_ + queue_count_) % kQueueSize)] = static_cast<std::uint8_t>(code);
    ++queue_count_;
  }
}

void Keyboard::update(const emu::InputFrame& input) {
  for (std::size_t key = 0; key < kKeys; ++key) {
    if (buttons_[key] == kNone) {
      continue;
    }
    const bool down = input.pressed(static_cast<std::size_t>(buttons_[key]));
    if (down == down_[key]) {
      continue;
    }
    down_[key] = down;
    bool on = down;
    const int number = static_cast<int>(key);
    if (number == kCaps || number == kKana) {
      // These two lock.
      if (!down) {
        continue;
      }
      bool& lock = number == kCaps ? caps_ : kana_;
      lock = !lock;
      on = lock;
    }
    if (const int code = code_of(number); code != kNone) {
      push(code | (on ? 0 : kBreak));
    }
  }

  rows_.fill(0xFF);
  const auto pull = [&](int key) {
    rows_[static_cast<std::size_t>(key / 8)] &= static_cast<std::uint8_t>(~(1 << (key % 8)));
  };
  for (int key = 0; key < static_cast<int>(kKeys); ++key) {
    const bool on = key == kCaps ? caps_ : key == kKana ? kana_ : down_[static_cast<std::size_t>(key)];
    if (on) {
      pull(key);
    }
  }
  // The keys that the first PC-8801s didn't have are also seen where those had them.
  const auto held = [&](int key) { return down_[static_cast<std::size_t>(key)]; };
  if (held(kLeftShift) || held(kRightShift) || held(kInsert)) {
    pull(kShift);
  }
  if (held(kMainReturn) || held(kKeypadReturn)) {
    pull(kReturn);
  }
  if (held(kBackspace) || held(kInsert) || held(kDelete)) {
    pull(kInsertDelete);
  }
}

std::uint8_t Keyboard::read_code() {
  taken_ = true;
  return code_;
}

void Keyboard::command(std::uint8_t value) {
  // The BIOS writes 81 to start the keyboard and then 4D. MAME's notes on the bits have the mode set by 11xxxxxx, but
  // 4D is 01001101.
  if ((value & 0x40) != 0) {
    repeats_ = (value & kAutoRepeat) != 0;
  } else if ((value & 0x81) == 0x81) {
    queue_count_ = 0;
    repeating_ = kNone;
  }
}

bool Keyboard::run_to(std::int64_t time) {
  if (time < next_event_) {
    return false;
  }
  next_event_ = time + kScan;
  if (!taken_ && time - code_time_ < kUnread) {
    return false;
  }
  if (queue_count_ == 0 && repeats_ && repeating_ != kNone && time >= repeat_time_) {
    push(repeating_);
  }
  if (queue_count_ == 0) {
    return false;
  }
  code_ = queue_[static_cast<std::size_t>(queue_head_)];
  queue_head_ = (queue_head_ + 1) % kQueueSize;
  --queue_count_;
  taken_ = false;
  code_time_ = time;
  if (code_ < 0x70) {
    const bool again = code_ == repeating_;
    repeating_ = code_;
    repeat_time_ = time + (again ? kRepeatPeriod : kRepeatDelay);
  } else if (code_ == (repeating_ | kBreak)) {
    repeating_ = kNone;
  }
  return true;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Key& key : kKeyboard) {
    if (key.place != kNone && key.host[0] != 0) {
      result[control_name(key)] = key.host;
    }
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows(6);
  for (const Key& key : kKeyboard) {
    emu::KeyCap cap;
    cap.width = key.width;
    if (key.place != kNone) {
      cap.control = control_name(key);
      cap.label = legend(key.name);
      cap.alt = key.shifted;
      cap.sticky = key.code == 0x70 || key.code == 0x73 || key.code == 0x74;
      // The characters and the keypad's digits are the light keys.
      const bool character = (key.code >= 0x01 && key.code <= 0x0D) || (key.code >= 0x10 && key.code <= 0x34);
      const bool digit = key.code >= 0x42 && key.code <= 0x50;
      cap.modifier = !(character || digit) || key.code == 0x1C;
    }
    rows[static_cast<std::size_t>(key.row)].keys.push_back(std::move(cap));
  }
  return rows;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> result;
  if (caps_) {
    result.emplace_back("Key CAPS");
  }
  if (kana_) {
    result.emplace_back("Key KANA");
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("rows", std::span(rows_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_count", queue_count_);
    archive.sync("code", code_);
    archive.sync("taken", taken_);
    archive.sync("repeats", repeats_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("code_time", code_time_);
    archive.sync("next_event", next_event_);
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
  });
}

} // namespace vitrine::cores::pc88va
