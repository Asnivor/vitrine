// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/keyboard.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::int64_t kMillisecond = kTicksPerSecond / 1000;
// A start bit and eight of data at about 10 kHz.
constexpr std::int64_t kCodeTime = kMillisecond;
// The clock line has to be low this long; the self-test then takes about as long as this.
constexpr std::int64_t kResetHold = 10 * kMillisecond;
constexpr std::int64_t kSelfTest = 5 * kMillisecond;
constexpr std::int64_t kRepeatDelay = 500 * kMillisecond;
constexpr std::int64_t kRepeatPeriod = kTicksPerSecond / 11;
constexpr std::uint8_t kSelfTestPassed = 0xAA;
constexpr std::uint8_t kOverrun = 0xFF;

// Scan codes and where the keys are (Technical Reference, "Keyboard"). A code of 0 is a gap.
struct Key {
  int code;
  int row;
  const char* name;
  const char* legend;
  const char* shifted;
  const char* host;
  float width;
  bool grey;
};

constexpr Key kKeys[] = {
    {0x3B, 0, "F1", "F1", "", "", 1, true},
    {0x3C, 0, "F2", "F2", "", "", 1, true},
    {0, 0, "", "", "", "", 0.5F, false},
    {0x01, 0, "Esc", "Esc", "", "Esc", 1, true},
    {0x02, 0, "1", "1", "!", "1", 1, false},
    {0x03, 0, "2", "2", "@", "2", 1, false},
    {0x04, 0, "3", "3", "#", "3", 1, false},
    {0x05, 0, "4", "4", "$", "4", 1, false},
    {0x06, 0, "5", "5", "%", "5", 1, false},
    {0x07, 0, "6", "6", "^", "6", 1, false},
    {0x08, 0, "7", "7", "&", "7", 1, false},
    {0x09, 0, "8", "8", "*", "8", 1, false},
    {0x0A, 0, "9", "9", "(", "9", 1, false},
    {0x0B, 0, "0", "0", ")", "0", 1, false},
    {0x0C, 0, "-", "-", "_", "-", 1, false},
    {0x0D, 0, "=", "=", "+", "=", 1, false},
    {0x0E, 0, "Backspace", "\u2190", "", "Backspace", 2, true},
    {0x45, 0, "Num Lock", "Num Lock", "", "Numlock", 2, true},
    {0x46, 0, "Scroll Lock", "Scroll Lock", "Break", "ScrollLock", 2, true},
    {0x3D, 1, "F3", "F3", "", "", 1, true},
    {0x3E, 1, "F4", "F4", "", "", 1, true},
    {0, 1, "", "", "", "", 0.5F, false},
    {0x0F, 1, "Tab", "Tab", "", "Tab", 1.5F, true},
    {0x10, 1, "Q", "Q", "", "Q", 1, false},
    {0x11, 1, "W", "W", "", "W", 1, false},
    {0x12, 1, "E", "E", "", "E", 1, false},
    {0x13, 1, "R", "R", "", "R", 1, false},
    {0x14, 1, "T", "T", "", "T", 1, false},
    {0x15, 1, "Y", "Y", "", "Y", 1, false},
    {0x16, 1, "U", "U", "", "U", 1, false},
    {0x17, 1, "I", "I", "", "I", 1, false},
    {0x18, 1, "O", "O", "", "O", 1, false},
    {0x19, 1, "P", "P", "", "P", 1, false},
    {0x1A, 1, "[", "[", "{", "[", 1, false},
    {0x1B, 1, "]", "]", "}", "]", 1, false},
    {0, 1, "", "", "", "", 1.5F, false},
    {0x47, 1, "Num 7", "7", "Home", "Keypad 7, Home", 1, false},
    {0x48, 1, "Num 8", "8", "\u2191", "Keypad 8, Up", 1, false},
    {0x49, 1, "Num 9", "9", "PgUp", "Keypad 9, PageUp", 1, false},
    {0x4A, 1, "Num -", "-", "", "Keypad -", 1, true},
    {0x3F, 2, "F5", "F5", "", "", 1, true},
    {0x40, 2, "F6", "F6", "", "", 1, true},
    {0, 2, "", "", "", "", 0.5F, false},
    {0x1D, 2, "Ctrl", "Ctrl", "", "Left Ctrl, Right Ctrl", 1.75F, true},
    {0x1E, 2, "A", "A", "", "A", 1, false},
    {0x1F, 2, "S", "S", "", "S", 1, false},
    {0x20, 2, "D", "D", "", "D", 1, false},
    {0x21, 2, "F", "F", "", "F", 1, false},
    {0x22, 2, "G", "G", "", "G", 1, false},
    {0x23, 2, "H", "H", "", "H", 1, false},
    {0x24, 2, "J", "J", "", "J", 1, false},
    {0x25, 2, "K", "K", "", "K", 1, false},
    {0x26, 2, "L", "L", "", "L", 1, false},
    {0x27, 2, ";", ";", ":", ";", 1, false},
    {0x28, 2, "'", "'", "\"", "'", 1, false},
    {0x29, 2, "`", "`", "~", "`", 1, false},
    {0x1C, 2, "Enter", "\u21B5", "", "Return, Keypad Enter", 1.25F, true},
    {0x4B, 2, "Num 4", "4", "\u2190", "Keypad 4, Left", 1, false},
    {0x4C, 2, "Num 5", "5", "", "Keypad 5", 1, false},
    {0x4D, 2, "Num 6", "6", "\u2192", "Keypad 6, Right", 1, false},
    {0x4E, 2, "Num +", "+", "", "Keypad +", 1, true},
    {0x41, 3, "F7", "F7", "", "", 1, true},
    {0x42, 3, "F8", "F8", "", "", 1, true},
    {0, 3, "", "", "", "", 0.5F, false},
    {0x2A, 3, "Left Shift", "\u21E7", "", "Left Shift", 1.25F, true},
    {0x2B, 3, "\\", "\\", "|", "\\", 1, false},
    {0x2C, 3, "Z", "Z", "", "Z", 1, false},
    {0x2D, 3, "X", "X", "", "X", 1, false},
    {0x2E, 3, "C", "C", "", "C", 1, false},
    {0x2F, 3, "V", "V", "", "V", 1, false},
    {0x30, 3, "B", "B", "", "B", 1, false},
    {0x31, 3, "N", "N", "", "N", 1, false},
    {0x32, 3, "M", "M", "", "M", 1, false},
    {0x33, 3, ",", ",", "<", ",", 1, false},
    {0x34, 3, ".", ".", ">", ".", 1, false},
    {0x35, 3, "/", "/", "?", "/", 1, false},
    {0x36, 3, "Right Shift", "\u21E7", "", "Right Shift", 1.75F, true},
    {0x37, 3, "PrtSc", "*", "PrtSc", "Keypad *", 1, true},
    {0x4F, 3, "Num 1", "1", "End", "Keypad 1, End", 1, false},
    {0x50, 3, "Num 2", "2", "\u2193", "Keypad 2, Down", 1, false},
    {0x51, 3, "Num 3", "3", "PgDn", "Keypad 3, PageDown", 1, false},
    {0, 3, "", "", "", "", 1, false},
    {0x43, 4, "F9", "F9", "", "", 1, true},
    {0x44, 4, "F10", "F10", "", "", 1, true},
    {0, 4, "", "", "", "", 2.75F, false},
    {0x38, 4, "Alt", "Alt", "", "Left Alt", 1.75F, true},
    {0x39, 4, "Space", "", "", "Space", 8, false},
    {0x3A, 4, "Caps Lock", "Caps Lock", "", "CapsLock", 1.75F, true},
    {0, 4, "", "", "", "", 0.25F, false},
    {0x52, 4, "Num 0", "0", "Ins", "Keypad 0, Insert", 1.75F, false},
    {0x53, 4, "Num .", ".", "Del", "Keypad ., Delete", 1.75F, false},
};
constexpr std::size_t kRows = 5;

std::string control_name(const Key& key) { return std::string("Key ") + key.name; }

bool is_shift(int code) { return code == 0x1D || code == 0x2A || code == 0x36 || code == 0x38; }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  for (const Key& key : kKeys) {
    if (key.code != 0) {
      buttons_[static_cast<std::size_t>(key.code)] = controller.add_button(control_name(key), "Keyboard") + 1;
    }
  }
}

void Keyboard::reset(std::int64_t time) {
  down_.fill(false);
  queue_head_ = 0;
  queue_count_ = 0;
  sending_ = -1;
  repeating_ = 0;
  repeat_time_ = kNever;
  sent_time_ = kNever;
  clock_low_since_ = kNever;
  reset_time_ = kNever;
  schedule(time);
}

void Keyboard::push(std::uint8_t code) {
  if (queue_count_ == kQueueSize) {
    queue_[static_cast<std::size_t>((queue_head_ + kQueueSize - 1) % kQueueSize)] = kOverrun;
    return;
  }
  queue_[static_cast<std::size_t>((queue_head_ + queue_count_) % kQueueSize)] = code;
  ++queue_count_;
}

void Keyboard::update(const emu::InputFrame& input) {
  for (std::size_t code = 1; code < buttons_.size(); ++code) {
    if (buttons_[code] == 0) {
      continue;
    }
    const bool down = input.pressed(buttons_[code] - 1);
    if (down == down_[code]) {
      continue;
    }
    down_[code] = down;
    if (reset_time_ != kNever || clock_low_since_ != kNever) {
      continue; // it isn't scanning
    }
    push(static_cast<std::uint8_t>(code | (down ? 0 : 0x80)));
    if (down) {
      repeating_ = static_cast<int>(code);
      repeat_time_ = 0; // counted from when it is next looked at
    } else if (repeating_ == static_cast<int>(code)) {
      repeating_ = 0;
      repeat_time_ = kNever;
    }
  }
  next_event_ = 0;
}

void Keyboard::set_clock(bool high, std::int64_t time) {
  if (!high) {
    if (clock_low_since_ == kNever) {
      clock_low_since_ = time;
    }
  } else if (clock_low_since_ != kNever) {
    const bool held = time - clock_low_since_ >= kResetHold;
    clock_low_since_ = kNever;
    if (held) {
      queue_count_ = 0;
      sending_ = -1;
      sent_time_ = kNever;
      repeating_ = 0;
      repeat_time_ = kNever;
      reset_time_ = time + kSelfTest;
    }
  }
  schedule(time);
}

void Keyboard::set_ready(bool ready, std::int64_t time) {
  ready_ = ready;
  schedule(time);
}

int Keyboard::receive(std::int64_t time) {
  int arrived = -1;
  if (time >= reset_time_) {
    reset_time_ = kNever;
    down_.fill(false);
    push(kSelfTestPassed);
  }
  if (time >= sent_time_) {
    arrived = sending_;
    sending_ = -1;
    sent_time_ = kNever;
    ready_ = false;
  }
  if (repeating_ != 0) {
    if (repeat_time_ == 0) {
      repeat_time_ = time + kRepeatDelay;
    } else if (time >= repeat_time_) {
      // One waits at most, or the key would go on after it is let go.
      if (queue_count_ == 0) {
        push(static_cast<std::uint8_t>(repeating_));
      }
      repeat_time_ = time + kRepeatPeriod;
    }
  }
  schedule(time);
  return arrived;
}

void Keyboard::schedule(std::int64_t time) {
  if (sending_ < 0 && queue_count_ != 0 && ready_ && clock_low_since_ == kNever) {
    sending_ = queue_[static_cast<std::size_t>(queue_head_)];
    queue_head_ = (queue_head_ + 1) % kQueueSize;
    --queue_count_;
    sent_time_ = time + kCodeTime;
  }
  next_event_ = std::min({sent_time_, repeat_time_, reset_time_});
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
  std::vector<emu::KeyboardRow> rows(kRows);
  for (const Key& key : kKeys) {
    emu::KeyCap cap;
    cap.width = key.width;
    if (key.code != 0) {
      cap.control = control_name(key);
      cap.label = key.legend;
      cap.alt = key.shifted;
      cap.sticky = is_shift(key.code);
      cap.modifier = key.grey;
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
    archive.sync("sending", sending_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("sent_time", sent_time_);
    archive.sync("reset_time", reset_time_);
    archive.sync("clock_low_since", clock_low_since_);
    archive.sync("next_event", next_event_);
    archive.sync("ready", ready_);
  });
}

} // namespace vitrine::cores::ibmpc
