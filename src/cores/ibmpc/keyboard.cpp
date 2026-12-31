// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/keyboard.h"

#include <algorithm>

#include "common/least.h"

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
// "More than one second", and then "every 83 milliseconds" (the PC1512 Technical Reference Manual, 1.15.4).
constexpr std::int64_t kAmstradRepeatDelay = 1000 * kMillisecond;
constexpr std::int64_t kAmstradRepeatPeriod = 83 * kMillisecond;
constexpr std::uint8_t kSelfTestPassed = 0xAA;
constexpr std::uint8_t kOverrun = 0xFF;

// What is plugged into an Amstrad keyboard, or passes through it, and the code each button sends.
struct PluggedIn {
  std::size_t code;
  const char* control;
};
constexpr std::size_t kFirstMouseButton = 0x7D;
constexpr std::array<PluggedIn, 6> kJoystick{{{0x7C, "P1 Up"},
                                              {0x7B, "P1 Down"},
                                              {0x7A, "P1 Left"},
                                              {0x79, "P1 Right"},
                                              {0x78, "P1 Fire 1"},
                                              {0x77, "P1 Fire 2"}}};
constexpr std::array<PluggedIn, 2> kMouseButtons{{{0x7E, "Mouse Left"}, {0x7D, "Mouse Right"}}};

// The enhanced keyboard's later keys, at places that no key's code has.
constexpr std::size_t kLaterKeys = 0x60;
constexpr std::array<int, 16> kLaterCodes{0x11C, 0x11D, 0x135, kPrintScreenKey, 0x138, kPauseKey, 0x147, 0x148,
                                          0x149, 0x14B, 0x14D, 0x14F,           0x150, 0x151,     0x152, 0x153};

std::size_t place_of(int code) {
  if (code < kExtendedKey) {
    return static_cast<std::size_t>(code);
  }
  const auto later = std::ranges::find(kLaterCodes, code);
  return kLaterKeys + static_cast<std::size_t>(later - kLaterCodes.begin());
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind, bool joystick) : kind_(kind) {
  for (const Key& key : keyboard_keys(kind).keys) {
    if (key.code != 0) {
      buttons_[place_of(key.code)] = controller.add_button(key_control(key), "Keyboard") + 1;
    }
  }
  if (joystick) {
    for (const PluggedIn& button : kJoystick) {
      buttons_[button.code] = controller.add_button(button.control, "Joystick") + 1;
    }
  }
  if (kind == KeyboardKind::kAmstrad85) {
    for (const PluggedIn& button : kMouseButtons) {
      buttons_[button.code] = controller.add_button(button.control, "Mouse") + 1;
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

void Keyboard::send(std::size_t place, bool down) {
  constexpr std::uint8_t kReleased = 0x80;
  constexpr std::uint8_t kExtension = 0xE0;
  constexpr std::uint8_t kShift = 0x2A;
  const auto change = static_cast<std::uint8_t>(down ? 0 : kReleased);
  if (kind_ != KeyboardKind::kEnhanced101 || place < kLaterKeys || place >= kLaterKeys + kLaterCodes.size()) {
    push(static_cast<std::uint8_t>(place | change));
    return;
  }
  const int code = kLaterCodes[place - kLaterKeys];
  const auto last = static_cast<std::uint8_t>((code & 0x7F) | change);
  if (code == kPauseKey) {
    // All of it when it goes down: Ctrl and Num Lock.
    if (down) {
      constexpr std::array<std::uint8_t, 6> kPause{0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5};
      for (const std::uint8_t part : kPause) {
        push(part);
      }
    }
  } else if (code == kPrintScreenKey) {
    const auto shift = static_cast<std::uint8_t>(kShift | change);
    for (const std::uint8_t part : {kExtension, down ? shift : last, kExtension, down ? last : shift}) {
      push(part);
    }
  } else {
    push(kExtension);
    push(last);
  }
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
    if (kind_ == KeyboardKind::kM24) {
      continue;
    }
    if (reset_time_ != kNever || clock_low_since_ != kNever) {
      continue; // it isn't scanning
    }
    send(code, down);
    const bool pause = kind_ == KeyboardKind::kEnhanced101 && code == place_of(kPauseKey);
    if (down && code < kFirstMouseButton && !pause) {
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
      repeat_time_ = time + (kind_ == KeyboardKind::kAmstrad85 ? kAmstradRepeatDelay : kRepeatDelay);
    } else if (time >= repeat_time_) {
      // One waits at most, or the key would go on after it is let go.
      if (queue_count_ == 0) {
        send(static_cast<std::size_t>(repeating_), true);
      }
      repeat_time_ = time + (kind_ == KeyboardKind::kAmstrad85 ? kAmstradRepeatPeriod : kRepeatPeriod);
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
  next_event_ = least(sent_time_, repeat_time_, reset_time_);
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const KeyboardKind kind :
       {KeyboardKind::kPc83, KeyboardKind::kJr62, KeyboardKind::kTandy90, KeyboardKind::kAmstrad85, KeyboardKind::kAt84,
        KeyboardKind::kEnhanced101, KeyboardKind::kEs92, KeyboardKind::kIskra}) {
    for (const Key& key : keyboard_keys(kind).keys) {
      if (key.host[0] != 0) {
        result.emplace(key_control(key), key.host);
      }
    }
  }
  return result;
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
