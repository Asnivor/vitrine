// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8042/at_keyboard.h"

#include "devices/io/i8042/scan_codes.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kAcknowledge = 0xFA;
constexpr std::uint8_t kResend = 0xFE;
constexpr std::uint8_t kSelfTestPassed = 0xAA;

// The keys between the letters and the keypad, which the enhanced keyboard added: a PC that doesn't know them has to
// see the keypad's keys with Num Lock and Shift out of the way.
bool is_navigation(std::uint16_t code) {
  switch (code) {
  case 0xE070: // Insert
  case 0xE071: // Delete
  case 0xE06C: // Home
  case 0xE069: // End
  case 0xE07D: // Page Up
  case 0xE07A: // Page Down
  case 0xE075: // the arrows
  case 0xE072:
  case 0xE06B:
  case 0xE074:
    return true;
  default:
    return false;
  }
}

} // namespace

void AtKeyboard::power_on() {
  count_ = 0;
  command_ = 0;
  leds_ = 0;
  scan_set_ = 2;
  set_defaults();
  self_test_ = kSelfTestMicroseconds;
}

void AtKeyboard::set_defaults() {
  count_ = 0;
  enabled_ = true;
  repeating_ = 0;
  repeat_delay_ = 500'000;
  repeat_period_ = 91'743; // 10.9 a second
}

bool AtKeyboard::is_down(std::uint16_t code) const {
  const int index = (code & 0x7F) + (code >= 0xE000 ? 128 : 0);
  return ((down_[static_cast<std::size_t>(index >> 6)] >> (index & 63)) & 1) != 0;
}

void AtKeyboard::mark(std::uint16_t code, bool down) {
  const int index = (code & 0x7F) + (code >= 0xE000 ? 128 : 0);
  const std::uint64_t bit = std::uint64_t{1} << (index & 63);
  std::uint64_t& word = down_[static_cast<std::size_t>(index >> 6)];
  word = down ? word | bit : word & ~bit;
}

void AtKeyboard::put(std::uint8_t value) {
  if (count_ >= kBufferSize) {
    buffer_[kBufferSize - 1] = scan_set_ == 1 ? 0xFF : 0x00; // the overrun code
    return;
  }
  buffer_[static_cast<std::size_t>(count_++)] = value;
}

void AtKeyboard::answer(std::uint8_t value) {
  if (count_ == static_cast<int>(buffer_.size())) {
    --count_;
  }
  std::copy_backward(buffer_.begin(), buffer_.begin() + count_, buffer_.begin() + count_ + 1);
  buffer_[0] = value;
  ++count_;
}

std::uint8_t AtKeyboard::take_byte() {
  last_sent_ = buffer_[0];
  std::copy(buffer_.begin() + 1, buffer_.begin() + count_, buffer_.begin());
  --count_;
  return last_sent_;
}

// One code with what goes before it. F7 is 83h in set 2, the only one over 7Fh.
void AtKeyboard::send_code(std::uint16_t code, bool pressed) {
  const auto low = static_cast<std::uint8_t>(code);
  if (code >= 0xE000) {
    put(0xE0);
  }
  if (scan_set_ == 1) {
    put(static_cast<std::uint8_t>(set1_from_set2(low) | (pressed ? 0 : 0x80)));
    return;
  }
  if (!pressed) {
    put(0xF0);
  }
  put(low);
}

void AtKeyboard::send_key(std::uint16_t code, bool pressed, bool repeated) {
  const bool control = is_down(0x14) || is_down(0xE014);
  if (code == kPause) { // it has no break code: everything comes when it goes down
    if (!pressed || repeated) {
      return;
    }
    if (control) {
      send_code(0xE07E, true);
      send_code(0xE07E, false);
      return;
    }
    put(0xE1);
    for (const bool down : {true, false}) {
      send_code(0x14, down);
      send_code(0x77, down);
    }
    return;
  }
  if (code == kPrintScreen) {
    if (is_down(0x11) || is_down(0xE011)) { // with Alt, SysRq
      send_code(0x84, pressed);
      return;
    }
    const bool wrapped = !control && !shifted();
    if (pressed && wrapped && !repeated) {
      send_code(0xE012, true);
    }
    send_code(code, pressed);
    if (!pressed && wrapped) {
      send_code(0xE012, false);
    }
    return;
  }
  if (!is_navigation(code) || repeated) {
    send_code(code, pressed);
    return;
  }
  // Shift is let go around the key, or pressed when Num Lock is on.
  const bool num_lock = (leds_ & 2) != 0;
  const bool lifts_left = !num_lock && is_down(0x12);
  const bool lifts_right = !num_lock && is_down(0x59);
  const bool adds = num_lock && !shifted();
  if (pressed) {
    if (lifts_left || adds) {
      send_code(0xE012, adds);
    }
    if (lifts_right) {
      send_code(0xE059, false);
    }
  }
  send_code(code, pressed);
  if (!pressed) {
    if (lifts_right) {
      send_code(0xE059, true);
    }
    if (lifts_left || adds) {
      send_code(0xE012, lifts_left);
    }
  }
}

void AtKeyboard::key(std::uint16_t code, bool pressed) {
  if (is_down(code) == pressed) {
    return;
  }
  mark(code, pressed);
  if (pressed) {
    repeating_ = code == kPause ? std::uint16_t{0} : code;
    repeat_time_ = repeat_delay_;
  } else if (repeating_ == code) {
    repeating_ = 0;
  }
  if (enabled_ && self_test_ == 0) {
    send_key(code, pressed, false);
  }
}

void AtKeyboard::advance(int microseconds) {
  if (self_test_ > 0) {
    self_test_ -= microseconds;
    if (self_test_ <= 0) {
      self_test_ = 0;
      put(kSelfTestPassed);
    }
    return;
  }
  if (repeating_ == 0 || !enabled_) {
    return;
  }
  repeat_time_ -= microseconds;
  if (repeat_time_ <= 0) {
    repeat_time_ += repeat_period_;
    send_key(repeating_, true, true);
  }
}

void AtKeyboard::receive(std::uint8_t value) {
  if (command_ != 0 && value < 0xED) { // a parameter; a new command takes the old one's place
    const std::uint8_t command = command_;
    command_ = 0;
    switch (command) {
    case 0xED:
      leds_ = value & 7;
      break;
    case 0xF0:
      if (value == 0) {
        answer(static_cast<std::uint8_t>(scan_set_));
      } else if (value <= 2) {
        scan_set_ = value;
      }
      break;
    default:
      repeat_delay_ = (((value >> 5) & 3) + 1) * 250'000;
      repeat_period_ = (8 + (value & 7)) * (1 << ((value >> 3) & 3)) * 4'170;
      break;
    }
    answer(kAcknowledge);
    return;
  }
  command_ = 0;
  switch (value) {
  case 0xED:
  case 0xF3:
    command_ = value;
    break;
  case 0xEE:
    answer(0xEE);
    return; // echo
  case 0xF0:
    if (model_ == Model::kEnhanced) {
      command_ = value;
      count_ = 0;
    }
    break;
  case 0xF2:
    if (model_ == Model::kEnhanced) {
      answer(0x83);
      answer(0xAB);
    }
    break;
  case 0xF4:
    count_ = 0;
    enabled_ = true;
    break;
  case 0xF5:
    set_defaults();
    enabled_ = false;
    break;
  case 0xF6:
    set_defaults();
    break;
  case 0xFE:
    answer(last_sent_);
    return;
  case 0xFF:
    power_on();
    break;
  default:
    if (value < 0xED) {
      answer(kResend); // no command
      return;
    }
    break; // the reserved ones do nothing
  }
  answer(kAcknowledge);
}

void AtKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("AtKeyboard", 1, [&] {
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("count", count_);
    archive.sync_array("down", std::span(down_));
    archive.sync("command", command_);
    archive.sync("last_sent", last_sent_);
    archive.sync("scan_set", scan_set_);
    archive.sync("leds", leds_);
    archive.sync("enabled", enabled_);
    archive.sync("self_test", self_test_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("repeat_delay", repeat_delay_);
    archive.sync("repeat_period", repeat_period_);
  });
}

} // namespace vitrine::devices
