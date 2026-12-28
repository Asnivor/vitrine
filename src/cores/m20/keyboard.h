// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20_kbd.cpp (BSD-3-Clause, copyright-holders Carl, Vas Crabb)

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::m20 {

struct Key {
  const char* control;
  std::uint8_t code; // what the keyboard sends for the key alone
};

// The keys that have a code: the letters in the order of the American keyboard, whatever is printed on them.
inline constexpr std::array<Key, 68> kKeys = {{
    {"Key Reset", 0x00},      {"Key Backslash", 0x01},    {"Key A", 0x02},          {"Key B", 0x03},
    {"Key C", 0x04},          {"Key D", 0x05},            {"Key E", 0x06},          {"Key F", 0x07},
    {"Key G", 0x08},          {"Key H", 0x09},            {"Key I", 0x0A},          {"Key J", 0x0B},
    {"Key K", 0x0C},          {"Key L", 0x0D},            {"Key M", 0x0E},          {"Key N", 0x0F},
    {"Key O", 0x10},          {"Key P", 0x11},            {"Key Q", 0x12},          {"Key R", 0x13},
    {"Key S", 0x14},          {"Key T", 0x15},            {"Key U", 0x16},          {"Key V", 0x17},
    {"Key W", 0x18},          {"Key X", 0x19},            {"Key Y", 0x1A},          {"Key Z", 0x1B},
    {"Key 0", 0x1C},          {"Key 1", 0x1D},            {"Key 2", 0x1E},          {"Key 3", 0x1F},
    {"Key 4", 0x20},          {"Key 5", 0x21},            {"Key 6", 0x22},          {"Key 7", 0x23},
    {"Key 8", 0x24},          {"Key 9", 0x25},            {"Key Minus", 0x26},      {"Key Caret", 0x27},
    {"Key At", 0x28},         {"Key Left Bracket", 0x29}, {"Key Semicolon", 0x2A},  {"Key Colon", 0x2B},
    {"Key Right Bracket", 0x2C}, {"Key Comma", 0x2D},     {"Key Period", 0x2E},     {"Key Slash", 0x2F},
    {"Key Space", 0xC0},      {"Key Return", 0xC1},       {"Key S1", 0xC2},         {"Key S2", 0xC3},
    {"Key Pad Period", 0xC4}, {"Key Pad 0", 0xC5},        {"Key Pad 00", 0xC6},     {"Key Pad 1", 0xC7},
    {"Key Pad 2", 0xC8},      {"Key Pad 3", 0xC9},        {"Key Pad 4", 0xCA},      {"Key Pad 5", 0xCB},
    {"Key Pad 6", 0xCC},      {"Key Pad 7", 0xCD},        {"Key Pad 8", 0xCE},      {"Key Pad 9", 0xCF},
    {"Key Pad Plus", 0xD0},   {"Key Pad Minus", 0xD1},    {"Key Pad Multiply", 0xD2}, {"Key Pad Divide", 0xD3},
}};

// The keyboard as it looks, for the on-screen keyboard: Olivetti's hardware manual, figure 2-41.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

// The M20's keyboard, whose processor (an 8048, not dumped) scans the keys and has a serial line of 1200 baud to and
// from the computer. A key sends its code as it goes down, with an amount added for SHIFT, CTRL or COMMAND, and nothing
// as it comes up; held, it repeats. The buzzer, of 3100 Hz, is the machine's only sound.
//
// The codes and the answers to the computer's commands are known from what the computer's software expects. How soon a
// key repeats, and how often, are estimates.
class Keyboard {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr int kPitch = 3100; // of the buzzer, in Hz

  struct Modifiers {
    bool shift = false;
    bool control = false;
    bool command = false;
  };
  using Keys = std::array<bool, kKeys.size()>;

  explicit Keyboard(std::int64_t clock_hz) : clock_hz_(clock_hz) {}

  void reset();
  // The keys as they are from `now` on.
  void set_keys(const Keys& keys, Modifiers modifiers, std::int64_t now);
  // A command from the computer.
  void receive(std::uint8_t command, std::int64_t now);
  // A character for the computer, if one's last bit has gone out by `now`.
  [[nodiscard]] std::optional<std::uint8_t> take_character(std::int64_t now);
  // The buzzer's level at `now`, and when it next changes.
  [[nodiscard]] bool buzzer(std::int64_t now) const;
  [[nodiscard]] std::int64_t next_buzzer_edge(std::int64_t now) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kQueueSize = 16;
  static constexpr int kNoKey = -1;

  void press(int key, std::int64_t now);
  void send(std::uint8_t character, std::int64_t now);
  [[nodiscard]] std::int64_t milliseconds(int count) const { return clock_hz_ * count / 1000; }

  std::int64_t clock_hz_;
  std::array<std::uint8_t, kKeys.size()> down_{};
  Modifiers modifiers_;
  int held_ = kNoKey; // the key that repeats
  std::int64_t repeat_at_ = kNever;
  std::array<std::uint8_t, kQueueSize> queue_{}; // characters to send
  std::uint8_t queued_ = 0;
  std::int64_t sent_at_ = kNever; // when the first of them has gone
  std::int64_t buzz_start_ = 0;
  std::int64_t buzz_end_ = 0;
};

} // namespace vitrine::cores::m20
