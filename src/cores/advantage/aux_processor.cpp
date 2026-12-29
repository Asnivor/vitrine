// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/advantage/aux_processor.h"

#include <algorithm>

namespace vitrine::cores::advantage {
namespace {

constexpr std::int64_t kMillisecond = 4'000;         // of the Z80's clocks
constexpr std::int64_t kAnswerClocks = kMillisecond; // 0.5 to 1.5 ms
constexpr std::int64_t kRepeatClocks = 800 * kMillisecond;
constexpr std::int64_t kMotorClocks = 3'000 * kMillisecond; // after the last start command
constexpr std::uint8_t kRepeatCode = 0xFF;

constexpr int kShowSector = 0, kShowLow = 1, kShowHigh = 2, kInterruptFlag = 3, kCursorLock = 4, kStartMotors = 5,
              kResetFlagFirst = 6, kAllCaps = 7;

} // namespace

void AuxProcessor::power_on() { *this = {}; }

void AuxProcessor::hold(bool held) {
  if (held && !held_) {
    const Keys keys = keys_;
    const int wanted = wanted_;
    power_on();
    keys_ = keys;
    wanted_ = wanted;
  }
  held_ = held;
}

void AuxProcessor::command(int value, std::int64_t now) {
  if (value != wanted_) {
    wanted_ = value;
    due_ = now + kAnswerClocks;
  }
}

void AuxProcessor::run_to(std::int64_t now) {
  if (held_) {
    return;
  }
  if (wanted_ != carried_out_ && now >= due_) {
    carry_out(now);
  }
  if (carried_out_ == kStartMotors) {
    motors_until_ = now + kMotorClocks;
  }
  motors_ = now < motors_until_;
  if (last_key_ != 0 && !repeating_ && now >= repeats_at_) {
    repeating_ = true;
    store(kRepeatCode);
  }
}

void AuxProcessor::carry_out(std::int64_t now) {
  before_ = carried_out_;
  carried_out_ = wanted_;
  acknowledge_ = !acknowledge_;
  const auto shown = [this](bool flag) { nibble_ = flag ? 1 : 0; };
  switch (carried_out_) {
  case kShowLow:
    nibble_ = first() & 0x0F;
    break;
  case kShowHigh:
    nibble_ = first() >> 4;
    if (waiting_ > 0) {
      std::shift_left(buffer_.begin(), buffer_.end(), 1);
      --waiting_;
    }
    overrun_ = false;
    break;
  case kInterruptFlag:
    interrupt_flag_ = !interrupt_flag_;
    shown(interrupt_flag_);
    break;
  case kCursorLock:
    cursor_lock_ = !cursor_lock_;
    shown(cursor_lock_);
    break;
  case kStartMotors:
    motors_until_ = now + kMotorClocks;
    break;
  case kAllCaps:
    if (before_ == kResetFlagFirst) {
      reset_allowed_ = !reset_allowed_;
      shown(reset_allowed_);
    } else {
      all_caps_ = !all_caps_;
      shown(all_caps_);
    }
    break;
  default:
    break;
  }
}

std::uint8_t AuxProcessor::status(int sector) const {
  constexpr std::uint8_t kMotorsOff = 0x0E;
  const bool sectors = carried_out_ == kShowSector || carried_out_ == kStartMotors;
  const int low = !sectors ? nibble_ : motors_ ? sector : kMotorsOff;
  return static_cast<std::uint8_t>((acknowledge_ ? 0x80 : 0) | (waiting_ > 0 ? 0x40 : 0) | (overrun_ ? 0x20 : 0) |
                                   (repeating_ ? 0x10 : 0) | low);
}

bool AuxProcessor::take_reset() {
  const bool pressed = reset_pressed_;
  reset_pressed_ = false;
  return pressed;
}

void AuxProcessor::set_keys(const Keys& keys, std::int64_t now) {
  const Keys fresh = keys & ~keys_;
  keys_ = keys;
  if (held_) {
    return;
  }
  if (last_key_ != 0 && !keys_[static_cast<std::size_t>(last_key_)]) {
    last_key_ = 0;
    repeating_ = false;
  }
  if (fresh.none()) {
    return;
  }
  if (reset_allowed_ && keys_[kCommandKey] && keys_[kLeftShiftKey] && keys_[kRightShiftKey] && keys_[kDeleteKey]) {
    reset_pressed_ = true;
    return;
  }
  cursor_lock_ ^= fresh[kCursorLockKey];
  all_caps_ ^= fresh[kAllCapsKey];
  for (int key = 1; key < kKeys; ++key) {
    if (fresh[static_cast<std::size_t>(key)]) {
      press(key, now);
    }
  }
}

void AuxProcessor::press(int key, std::int64_t now) {
  const KeyCodes& codes = key_codes()[static_cast<std::size_t>(key)];
  if (!codes.sends) {
    return;
  }
  const bool shift = keys_[kLeftShiftKey] || keys_[kRightShiftKey];
  const bool control = keys_[kControlKey];
  const bool locked = !control && ((codes.lock == KeyCodes::kCapsLock && all_caps_) ||
                                   (codes.lock == KeyCodes::kCursorLock && cursor_lock_));
  if (keys_[kCommandKey] && codes.command != KeyCodes::kAsWithout) {
    store(codes.command);
  } else {
    store(codes.codes[(control ? 2u : 0u) + (shift || locked ? 1u : 0u)]);
  }
  last_key_ = key;
  repeating_ = false;
  repeats_at_ = now + kRepeatClocks;
}

void AuxProcessor::store(std::uint8_t code) {
  if (waiting_ == static_cast<int>(kBuffer)) {
    overrun_ = true;
    return;
  }
  buffer_[static_cast<std::size_t>(waiting_++)] = code;
}

void AuxProcessor::sync_state(emu::StateArchive& archive) {
  archive.section("advantage_aux", 1, [&] {
    for (std::size_t key = 0; key < keys_.size(); ++key) {
      bool down = keys_[key];
      archive.sync("key", down);
      keys_[key] = down;
    }
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("waiting", waiting_);
    archive.sync("overrun", overrun_);
    archive.sync("last_key", last_key_);
    archive.sync("repeats_at", repeats_at_);
    archive.sync("repeating", repeating_);
    archive.sync("held", held_);
    archive.sync("wanted", wanted_);
    archive.sync("carried_out", carried_out_);
    archive.sync("before", before_);
    archive.sync("due", due_);
    archive.sync("acknowledge", acknowledge_);
    archive.sync("nibble", nibble_);
    archive.sync("motors", motors_);
    archive.sync("motors_until", motors_until_);
    archive.sync("interrupt_flag", interrupt_flag_);
    archive.sync("reset_allowed", reset_allowed_);
    archive.sync("reset_pressed", reset_pressed_);
    archive.sync("cursor_lock", cursor_lock_);
    archive.sync("all_caps", all_caps_);
    if (archive.is_reading()) {
      waiting_ = std::clamp(waiting_, 0, static_cast<int>(kBuffer));
      last_key_ = std::clamp(last_key_, 0, kKeys - 1);
    }
  });
}

} // namespace vitrine::cores::advantage
