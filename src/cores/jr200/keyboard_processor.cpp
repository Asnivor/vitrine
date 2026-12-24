// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jr200/keyboard_processor.h"

#include "cores/jr200/keyboard.h"

#include <algorithm>
#include <limits>

namespace vitrine::cores::jr200 {
namespace {

constexpr std::uint8_t kLetters = 0x14;
constexpr std::uint8_t kGraphics = 0x80;
constexpr std::uint8_t kKanaLetters = 0xA0;
constexpr std::uint8_t kSwitchSlow = 0x64; // what follows the character set says the tape's speed: 0 is 2400 baud

// Estimates. The sticks' is the one measured: STICK takes about a quarter of a frame for its three bytes.
constexpr int kCharacterMicroseconds = 400;
constexpr int kByteMicroseconds = 1300;
constexpr int kFramesToRepeat = 30;
constexpr int kFramesBetweenRepeats = 5;
constexpr int kClickEdges = 8;
constexpr int kClickHalfMicroseconds = 250;

constexpr int kMicrosecondsPerSecond = 1'000'000;

int cycles_of(int microseconds, int clock_hz) {
  return static_cast<int>(static_cast<std::int64_t>(microseconds) * clock_hz / kMicrosecondsPerSecond);
}

} // namespace

void KeyboardProcessor::power_on(std::span<const std::uint8_t> characters, bool slow_tape) {
  *this = KeyboardProcessor(clock_hz_);
  characters_ = characters;
  slow_tape_ = slow_tape;
  mode_ = kLetters;
}

void KeyboardProcessor::send(std::uint8_t value) {
  if (queued_ == kQueueSize) {
    return;
  }
  if (!more() && !data_ready_) {
    wait_ = cycles_of(kByteMicroseconds, clock_hz_);
  }
  queue_[(first_ + queued_) % kQueueSize] = value;
  ++queued_;
}

void KeyboardProcessor::type(std::uint8_t code, std::string_view word) {
  if (word.empty()) {
    send(code);
  } else {
    for (const char character : word) {
      send(static_cast<std::uint8_t>(character));
    }
  }
  click_edges_ = kClickEdges;
  click_wait_ = cycles_of(kClickHalfMicroseconds, clock_hz_);
}

void KeyboardProcessor::scan(std::span<const std::uint32_t> lines, std::uint8_t first_stick,
                             std::uint8_t second_stick) {
  sticks_ = {static_cast<std::uint8_t>(~first_stick), static_cast<std::uint8_t>(~second_stick)};
  const std::uint32_t modifiers = lines[kModifierLine];
  const bool shift = (modifiers & kShift) != 0;
  const bool control = (modifiers & kControl) != 0;

  bool pressed = false;
  for (std::size_t line = 0; line < kKeyLines; ++line) {
    std::uint32_t keys = lines[line] & ~down_[line];
    down_[line] = lines[line];
    if (line == kModifierLine) {
      keys &= ~(kShift | kControl);
    }
    for (std::size_t bit = 0; bit < kKeysPerLine; ++bit) {
      if (((keys >> bit) & 1) != 0) {
        last_line_ = static_cast<int>(line);
        last_bit_ = static_cast<int>(bit);
        pressed = true;
      }
    }
  }
  if (last_line_ < 0 || ((lines[static_cast<std::size_t>(last_line_)] >> last_bit_) & 1) == 0) {
    last_line_ = -1;
    code_ = 0;
    return;
  }
  if (!pressed) {
    --repeat_;
    if (repeat_ > 0) {
      return;
    }
  }
  repeat_ = pressed ? kFramesToRepeat : kFramesBetweenRepeats;

  const KeyCodes& codes = key_codes(static_cast<std::size_t>(last_line_), static_cast<std::size_t>(last_bit_));
  std::string_view word;
  if (control && (control_ & kPlainKeys) == 0) {
    code_ = codes.plain;
    word = codes.word;
  } else if (control && codes.plain >= 0x40 && codes.plain < 0x80) {
    code_ = codes.plain & 0x1F;
  } else if (mode_ == kGraphics) {
    code_ = shift ? codes.graph_shifted : codes.graph;
  } else if (mode_ == kKanaLetters) {
    code_ = shift ? codes.kana_shifted : codes.kana;
  } else {
    code_ = shift ? codes.shifted : codes.plain;
  }
  const bool chooses_mode = code_ == kLetters || code_ == kGraphics || code_ == kKanaLetters;
  if (chooses_mode && last_line_ == static_cast<int>(kModifierLine)) {
    mode_ = code_;
  }
  type(code_, word);
}

// Each line works as it goes high again.
void KeyboardProcessor::set_control(std::uint8_t lines) {
  const auto risen = static_cast<std::uint8_t>(lines & ~control_);
  control_ = lines;
  if ((risen & kAsk) != 0) {
    if (!characters_sent_ || sending_characters_) {
      characters_sent_ = true;
      sending_characters_ = true;
      character_ = 0;
      data_ready_ = false;
      wait_ = cycles_of(kCharacterMicroseconds, clock_hz_);
    } else {
      send(code_);
      send(sticks_[0]);
      send(sticks_[1]);
    }
  }
  if ((risen & kAcknowledge) != 0 && data_ready_) {
    data_ready_ = false;
    wait_ = cycles_of(sending_characters_ ? kCharacterMicroseconds : kByteMicroseconds, clock_hz_);
  }
}

int KeyboardProcessor::cycles_to_event() const {
  int cycles = std::numeric_limits<int>::max();
  if (!data_ready_ && more()) {
    cycles = wait_;
  }
  if (click_edges_ > 0) {
    cycles = std::min(cycles, click_wait_);
  }
  return std::max(cycles, 1);
}

void KeyboardProcessor::run(int cycles) {
  if (!data_ready_ && more()) {
    wait_ -= cycles;
    if (wait_ <= 0) {
      if (sending_characters_) {
        const bool last = character_ == characters_.size();
        data_ = !last ? characters_[character_] : slow_tape_ ? kSwitchSlow : std::uint8_t{0};
        ++character_;
        sending_characters_ = !last;
      } else {
        data_ = queue_[first_];
        first_ = (first_ + 1) % kQueueSize;
        --queued_;
      }
      data_ready_ = true;
    }
  }
  if (click_edges_ > 0) {
    click_wait_ -= cycles;
    if (click_wait_ <= 0) {
      click_ = !click_;
      --click_edges_;
      click_wait_ = cycles_of(kClickHalfMicroseconds, clock_hz_);
    }
  }
}

void KeyboardProcessor::sync_state(emu::StateArchive& archive) {
  archive.section("MN1544", 1, [&] {
    archive.sync("characters_sent", characters_sent_);
    archive.sync("sending_characters", sending_characters_);
    auto character = static_cast<std::uint32_t>(character_);
    auto first = static_cast<std::uint32_t>(first_);
    auto queued = static_cast<std::uint32_t>(queued_);
    archive.sync("character", character);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first);
    archive.sync("queued", queued);
    character_ = character;
    first_ = first % kQueueSize;
    queued_ = std::min<std::size_t>(queued, kQueueSize);
    archive.sync("wait", wait_);
    archive.sync("control", control_);
    archive.sync("data", data_);
    archive.sync("data_ready", data_ready_);
    archive.sync("mode", mode_);
    archive.sync_array("down", std::span(down_));
    archive.sync("last_line", last_line_);
    archive.sync("last_bit", last_bit_);
    archive.sync("code", code_);
    archive.sync("repeat", repeat_);
    archive.sync_array("sticks", std::span(sticks_));
    archive.sync("click_edges", click_edges_);
    archive.sync("click_wait", click_wait_);
    archive.sync("click", click_);
  });
}

} // namespace vitrine::cores::jr200
