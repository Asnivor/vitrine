// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20_kbd.cpp (BSD-3-Clause, copyright-holders Carl, Vas Crabb)

#include "cores/m20/keyboard.h"

#include "cores/cpm/key_caps.h"

#include <algorithm>

namespace vitrine::cores::m20 {
namespace {

constexpr int kBaud = 1200;
constexpr int kBitsPerCharacter = 11; // a start bit, eight of data and two stop bits
constexpr int kRepeatDelayMs = 500;
constexpr int kRepeatIntervalMs = 80;
constexpr int kBuzzMs = 50;

// What the modifiers add to a key's code.
constexpr int kShift = 0x30;
constexpr int kControl = 0x60;
constexpr int kCommand = 0x90;

// The computer's commands.
constexpr std::uint8_t kIdentify = 0x03;
constexpr std::uint8_t kIdentity = 0x0F;
constexpr std::uint8_t kBuzz = 0x0A;
constexpr std::uint8_t kSelfTest = 0x80; // which is answered with the same

} // namespace

void Keyboard::reset() {
  held_ = kNoKey;
  repeat_at_ = kNever;
  queued_ = 0;
  sent_at_ = kNever;
  buzz_start_ = 0;
  buzz_end_ = 0;
}

void Keyboard::set_keys(const Keys& keys, Modifiers modifiers, std::int64_t now) {
  modifiers_ = modifiers;
  for (std::size_t key = 0; key < keys.size(); ++key) {
    const bool was_down = down_[key] != 0;
    down_[key] = keys[key] ? 1 : 0;
    if (keys[key] && !was_down) {
      press(static_cast<int>(key), now);
      held_ = static_cast<int>(key);
      repeat_at_ = now + milliseconds(kRepeatDelayMs);
    }
  }
  if (held_ != kNoKey && down_[static_cast<std::size_t>(held_)] == 0) {
    held_ = kNoKey;
    repeat_at_ = kNever;
  }
}

void Keyboard::press(int key, std::int64_t now) {
  int code = kKeys[static_cast<std::size_t>(key)].code;
  if (modifiers_.command) {
    code += kCommand;
  } else if (modifiers_.control) {
    code += kControl;
  } else if (modifiers_.shift) {
    code += kShift;
  }
  // The keypad's codes with COMMAND run past a byte, and start again at 0x50.
  send(static_cast<std::uint8_t>(code), now);
}

void Keyboard::send(std::uint8_t character, std::int64_t now) {
  if (queued_ == queue_.size()) {
    return;
  }
  queue_[queued_] = character;
  ++queued_;
  if (queued_ == 1) {
    sent_at_ = now + clock_hz_ * kBitsPerCharacter / kBaud;
  }
}

void Keyboard::receive(std::uint8_t command, std::int64_t now) {
  if (command == kIdentify) {
    send(kIdentity, now);
  } else if (command == kSelfTest) {
    send(kSelfTest, now);
  } else if (command == kBuzz) {
    buzz_start_ = now;
    buzz_end_ = now + milliseconds(kBuzzMs);
  }
}

std::optional<std::uint8_t> Keyboard::take_character(std::int64_t now) {
  if (now >= repeat_at_) {
    if (queued_ == 0) { // a repeat is dropped while the line is busy
      press(held_, now);
    }
    repeat_at_ = now + milliseconds(kRepeatIntervalMs);
  }
  if (now < sent_at_) {
    return std::nullopt;
  }
  const std::uint8_t character = queue_[0];
  std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
  --queued_;
  sent_at_ = queued_ == 0 ? kNever : sent_at_ + clock_hz_ * kBitsPerCharacter / kBaud;
  return character;
}

bool Keyboard::buzzer(std::int64_t now) const {
  if (now >= buzz_end_) {
    return false;
  }
  return (now - buzz_start_) * (2 * kPitch) / clock_hz_ % 2 == 0;
}

std::int64_t Keyboard::next_buzzer_edge(std::int64_t now) const {
  if (now >= buzz_end_) {
    return kNever;
  }
  constexpr int kEdgesPerSecond = 2 * kPitch;
  const std::int64_t edges = (now - buzz_start_) * kEdgesPerSecond / clock_hz_ + 1;
  const std::int64_t after = (edges * clock_hz_ + kEdgesPerSecond - 1) / kEdgesPerSecond;
  return std::min(buzz_start_ + after, buzz_end_);
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync("shift", modifiers_.shift);
    archive.sync("control", modifiers_.control);
    archive.sync("command", modifiers_.command);
    archive.sync("held", held_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("sent_at", sent_at_);
    archive.sync("buzz_start", buzz_start_);
    archive.sync("buzz_end", buzz_end_);
  });
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  using cpm::gap;
  using cpm::key;
  constexpr float kKeypadGap = 0.6f;
  const auto wide = [](const char* control, const char* label, float width) { return key(control, label, "", width); };
  const auto shift = [](const char* control, const char* label, float width) {
    auto cap = cpm::shift(control, label, width);
    cap.modifier = false; // of the letters' colour
    return cap;
  };
  auto command = shift("Key Command", "COMMAND", 1.5f);
  command.accent = true; // the yellow key; CTRL is light blue
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {key("Key Reset", "RESET"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "\""),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),
                  key("Key 7", "7", "'"),
                  key("Key 8", "8", "("),
                  key("Key 9", "9", ")"),
                  key("Key 0", "0", "_"),
                  key("Key Minus", "-", "="),
                  key("Key Caret", "^", "~"),
                  wide("Key S2", "S2", 2.0f),
                  gap(kKeypadGap),
                  key("Key Pad 7", "7"),
                  key("Key Pad 8", "8", cpm::kArrowUp),
                  key("Key Pad 9", "9"),
                  key("Key Pad Plus", "+")};
  rows[1].keys = {command,
                  key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  key("Key At", "@", "`"),
                  key("Key Left Bracket", "[", "{"),
                  wide("Key S1", "S1", 1.5f),
                  gap(kKeypadGap),
                  key("Key Pad 4", "4", cpm::kArrowLeft),
                  key("Key Pad 5", "5", "HOME"),
                  key("Key Pad 6", "6", cpm::kArrowRight),
                  key("Key Pad Minus", "-")};
  rows[2].indent = 0.75f;
  rows[2].keys = {cpm::shift("Key Ctrl", "CTRL", 1.0f),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", "+"),
                  key("Key Colon", ":", "*"),
                  key("Key Right Bracket", "]", "}"),
                  wide("Key Return", "\xE2\x86\xB5", 1.25f),
                  gap(kKeypadGap),
                  key("Key Pad 1", "1"),
                  key("Key Pad 2", "2", cpm::kArrowDown),
                  key("Key Pad 3", "3"),
                  key("Key Pad Multiply", "*")};
  rows[3].keys = {shift("Key Left Shift", "SHIFT", 1.25f),
                  key("Key Backslash", "\\", "|"),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ",", "<"),
                  key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),
                  shift("Key Right Shift", "SHIFT", 1.25f),
                  gap(1.5f + kKeypadGap),
                  key("Key Pad Period", "."),
                  key("Key Pad 0", "0"),
                  key("Key Pad 00", "00"),
                  key("Key Pad Divide", "/")};
  rows[4].indent = 2.75f;
  rows[4].keys = {key("Key Space", "", "", 7.0f)};
  return rows;
}

} // namespace vitrine::cores::m20
