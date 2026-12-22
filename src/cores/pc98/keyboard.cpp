// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/keyboard.h"

#include "cores/pc98/clock.h"

#include <algorithm>

namespace vitrine::cores::pc98 {
namespace {

// Eleven bits: a start bit, eight of data, odd parity and a stop bit.
constexpr std::int64_t kKeyboardByte = kTicksPerSecond * 11 / 19'200;
constexpr int kRepeatPeriodMs = 60;
constexpr int kBreak = 0x80;
constexpr int kAcknowledge = 0xFA;
constexpr int kRefuse = 0xFC;
constexpr int kNoCode = -1;

struct Key {
  int code;
  int row;
  const char* name;
  const char* host;
  float width;
};

constexpr Key kKeys[] = {
    {0x60, 0, "STOP", "", 1.25F},
    {0x61, 0, "COPY", "", 1.25F},
    {kNoCode, 0, "", "", 0.25F},
    {0x62, 0, "F1", "", 1.1F},
    {0x63, 0, "F2", "", 1.1F},
    {0x64, 0, "F3", "", 1.1F},
    {0x65, 0, "F4", "", 1.1F},
    {0x66, 0, "F5", "", 1.1F},
    {kNoCode, 0, "", "", 0.25F},
    {0x67, 0, "F6", "", 1.1F},
    {0x68, 0, "F7", "", 1.1F},
    {0x69, 0, "F8", "", 1.1F},
    {0x6A, 0, "F9", "", 1.1F},
    {0x6B, 0, "F10", "", 1.1F},
    {kNoCode, 0, "", "", 1},
    {0x52, 0, "VF1", "", 1},
    {0x53, 0, "VF2", "", 1},
    {0x54, 0, "VF3", "", 1},
    {0x55, 0, "VF4", "", 1},
    {0x56, 0, "VF5", "", 1},
    {0x00, 1, "ESC", "Esc", 1},
    {0x01, 1, "1", "1", 1},
    {0x02, 1, "2", "2", 1},
    {0x03, 1, "3", "3", 1},
    {0x04, 1, "4", "4", 1},
    {0x05, 1, "5", "5", 1},
    {0x06, 1, "6", "6", 1},
    {0x07, 1, "7", "7", 1},
    {0x08, 1, "8", "8", 1},
    {0x09, 1, "9", "9", 1},
    {0x0A, 1, "0", "0", 1},
    {0x0B, 1, "-", "-", 1},
    {0x0C, 1, "^", "=", 1},
    {0x0D, 1, "Yen", "\\", 1},
    {0x0E, 1, "BS", "Backspace", 1},
    {kNoCode, 1, "", "", 0.5F},
    {0x36, 1, "ROLL UP", "PageDown", 1},
    {0x37, 1, "ROLL DOWN", "PageUp", 1},
    {kNoCode, 1, "", "", 0.5F},
    {0x3E, 1, "HOME CLR", "Home", 1},
    {0x3F, 1, "HELP", "End", 1},
    {0x40, 1, "Keypad -", "Keypad -", 1},
    {0x41, 1, "Keypad /", "Keypad /", 1},
    {0x0F, 2, "TAB", "Tab", 1.5F},
    {0x10, 2, "Q", "Q", 1},
    {0x11, 2, "W", "W", 1},
    {0x12, 2, "E", "E", 1},
    {0x13, 2, "R", "R", 1},
    {0x14, 2, "T", "T", 1},
    {0x15, 2, "Y", "Y", 1},
    {0x16, 2, "U", "U", 1},
    {0x17, 2, "I", "I", 1},
    {0x18, 2, "O", "O", 1},
    {0x19, 2, "P", "P", 1},
    {0x1A, 2, "@", "[", 1},
    {0x1B, 2, "[", "]", 1},
    {0x1C, 2, "RETURN", "Return", 1.5F},
    {kNoCode, 2, "", "", 0.5F},
    {0x38, 2, "INS", "Insert", 1},
    {0x39, 2, "DEL", "Delete", 1},
    {kNoCode, 2, "", "", 0.5F},
    {0x42, 2, "Keypad 7", "Keypad 7", 1},
    {0x43, 2, "Keypad 8", "Keypad 8", 1},
    {0x44, 2, "Keypad 9", "Keypad 9", 1},
    {0x45, 2, "Keypad *", "Keypad *", 1},
    {0x74, 3, "CTRL", "Left Ctrl", 1},
    {0x71, 3, "CAPS", "Caps Lock", 0.9F},
    {0x1D, 3, "A", "A", 1},
    {0x1E, 3, "S", "S", 1},
    {0x1F, 3, "D", "D", 1},
    {0x20, 3, "F", "F", 1},
    {0x21, 3, "G", "G", 1},
    {0x22, 3, "H", "H", 1},
    {0x23, 3, "J", "J", 1},
    {0x24, 3, "K", "K", 1},
    {0x25, 3, "L", "L", 1},
    {0x26, 3, ";", ";", 1},
    {0x27, 3, ":", "'", 1},
    {0x28, 3, "]", "`", 1},
    {kNoCode, 3, "", "", 1.6F},
    {0x3A, 3, "Up", "Up", 2},
    {kNoCode, 3, "", "", 0.5F},
    {0x46, 3, "Keypad 4", "Keypad 4", 1},
    {0x47, 3, "Keypad 5", "Keypad 5", 1},
    {0x48, 3, "Keypad 6", "Keypad 6", 1},
    {0x49, 3, "Keypad +", "Keypad +", 1},
    {0x70, 4, "SHIFT", "Left Shift, Right Shift", 2.25F},
    {0x29, 4, "Z", "Z", 1},
    {0x2A, 4, "X", "X", 1},
    {0x2B, 4, "C", "C", 1},
    {0x2C, 4, "V", "V", 1},
    {0x2D, 4, "B", "B", 1},
    {0x2E, 4, "N", "N", 1},
    {0x2F, 4, "M", "M", 1},
    {0x30, 4, ",", ",", 1},
    {0x31, 4, ".", ".", 1},
    {0x32, 4, "/", "/", 1},
    {0x33, 4, "_", "", 1},
    {0x70, 4, "SHIFT", "Left Shift, Right Shift", 1.75F},
    {kNoCode, 4, "", "", 0.5F},
    {0x3B, 4, "Left", "Left", 1},
    {0x3C, 4, "Right", "Right", 1},
    {kNoCode, 4, "", "", 0.5F},
    {0x4A, 4, "Keypad 1", "Keypad 1", 1},
    {0x4B, 4, "Keypad 2", "Keypad 2", 1},
    {0x4C, 4, "Keypad 3", "Keypad 3", 1},
    {0x4D, 4, "Keypad =", "", 1},
    {kNoCode, 5, "", "", 1.5F},
    {0x72, 5, "KANA", "", 1},
    {0x73, 5, "GRPH", "Left Alt", 1.25F},
    {0x51, 5, "NFER", "", 1.75F},
    {0x34, 5, "SPACE", "Space", 5.5F},
    {0x35, 5, "XFER", "Right Alt", 1.75F},
    {kNoCode, 5, "", "", 2.75F},
    {0x3D, 5, "Down", "Down", 2},
    {kNoCode, 5, "", "", 0.5F},
    {0x4E, 5, "Keypad 0", "Keypad 0", 1},
    {0x4F, 5, "Keypad ,", "", 1},
    {0x50, 5, "Keypad .", "Keypad .", 1},
    {0x1C, 5, "RETURN", "Keypad Enter", 1},
};

std::string control_name(const Key& key) { return std::string("Key ") + key.name; }

std::string legend(const std::string& name) {
  static const std::map<std::string, std::string> kLegends{{"Yen", "\u00A5"}, {"KANA", "\u30AB\u30CA"}};
  if (const auto found = kLegends.find(name); found != kLegends.end()) {
    return found->second;
  }
  return name.starts_with("Keypad ") ? name.substr(7) : name;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool commands) : commands_(commands) {
  for (const Key& key : kKeys) {
    if (key.code == kNoCode) {
      continue;
    }
    std::size_t& button = buttons_[static_cast<std::size_t>(key.code)];
    if (button == 0) {
      // One more than its number, so that 0 is a code without a key.
      button = controller.add_button(control_name(key), "Keyboard") + 1;
    }
  }
}

void Keyboard::reset(std::int64_t time) {
  queue_count_ = 0;
  queue_head_ = 0;
  repeating_ = -1;
  repeat_delay_ms_ = 500;
  repeats_ = true;
  awaiting_ = 0;
  next_event_ = time + kKeyboardByte;
  // It reports the keys that are already down. The locks are mechanical and stay as they are.
  for (std::size_t code = 0; code < down_.size(); ++code) {
    const bool on = code == kCaps ? caps_ : code == kKana ? kana_ : down_[code];
    if (on) {
      push(static_cast<int>(code));
    }
  }
}

void Keyboard::push(int code) {
  if (queue_count_ < kQueueSize) {
    queue_[static_cast<std::size_t>((queue_head_ + queue_count_) % kQueueSize)] = static_cast<std::uint8_t>(code);
    ++queue_count_;
  }
}

void Keyboard::update(const emu::InputFrame& input) {
  for (std::size_t code = 0; code < buttons_.size(); ++code) {
    if (buttons_[code] == 0) {
      continue;
    }
    const bool down = input.pressed(buttons_[code] - 1);
    if (down == down_[code]) {
      continue;
    }
    down_[code] = down;
    if (!locks(code)) {
      push(static_cast<int>(code) | (down ? 0 : kBreak));
    } else if (down) {
      bool& on = code == kCaps ? caps_ : kana_;
      on = !on;
      push(static_cast<int>(code) | (on ? 0 : kBreak));
    }
  }
}

int Keyboard::send(std::int64_t time, bool allowed) {
  if (time < next_event_) {
    return -1;
  }
  int code = -1;
  if (allowed) {
    if (queue_count_ == 0 && repeating_ >= 0 && time >= repeat_time_) {
      push(repeating_ | kBreak);
      push(repeating_);
    }
    if (queue_count_ != 0) {
      code = queue_[static_cast<std::size_t>(queue_head_)];
      queue_head_ = (queue_head_ + 1) % kQueueSize;
      --queue_count_;
      if (code < 0x70) {
        const bool again = code == repeating_;
        repeating_ = repeats_ ? code : -1;
        repeat_time_ = time + (again ? kRepeatPeriodMs : repeat_delay_ms_) * kMillisecond;
      } else if (code == (repeating_ | kBreak) && !down_[static_cast<std::size_t>(repeating_)]) {
        repeating_ = -1;
      }
    }
  }
  // A code takes its time on the line; otherwise the keyboard looks again within a scan.
  next_event_ = time + (code >= 0 ? kKeyboardByte : kMillisecond);
  return code;
}

void Keyboard::command(std::uint8_t value, std::int64_t time) {
  if (value == 0xFF) {
    reset(time);
    return;
  }
  if (!commands_) {
    return;
  }
  if (awaiting_ == 0x9C) {
    static constexpr std::array<int, 4> kDelays{250, 500, 500, 1000};
    repeat_delay_ms_ = kDelays[static_cast<std::size_t>(value >> 5 & 3)];
    repeats_ = value != 0x70;
    push(kAcknowledge);
    awaiting_ = 0;
  } else if (awaiting_ == 0x9D) {
    push(kAcknowledge);
    if (value == 0x60) {
      push(0x70 | (kana_ ? 8 : 0) | (caps_ ? 4 : 0));
    } else if ((value & 0xF0) == 0x70) {
      kana_ = (value & 8) != 0;
      caps_ = (value & 4) != 0;
    }
    awaiting_ = 0;
  } else if (value == 0x9C || value == 0x9D) {
    awaiting_ = value;
    push(kAcknowledge);
  } else if (value == 0x9F) {
    // What kind it is.
    push(kAcknowledge);
    push(0xA0);
    push(0x80);
  } else {
    push(kRefuse);
  }
  next_event_ = std::min(next_event_, time + kKeyboardByte);
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Key& key : kKeys) {
    if (key.code == kNoCode || key.host[0] == 0) {
      continue;
    }
    std::string& binding = result[control_name(key)];
    if (binding.empty()) {
      binding = key.host;
    } else if (binding != key.host) {
      binding += std::string(", ") + key.host;
    }
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows(6);
  for (const Key& key : kKeys) {
    emu::KeyCap cap;
    cap.width = key.width;
    if (key.code != kNoCode) {
      cap.control = control_name(key);
      cap.label = legend(key.name);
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
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_count", queue_count_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("next_event", next_event_);
    archive.sync("repeat_delay", repeat_delay_ms_);
    archive.sync("awaiting", awaiting_);
    archive.sync("repeats", repeats_);
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
  });
}

} // namespace vitrine::cores::pc98
