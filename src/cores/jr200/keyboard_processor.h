// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::jr200 {

// The JR-200's second processor, a Matsushita MN1544 of 4 bits, by what it does: its program was never read out. It
// holds the character set, scans the keyboard and the joysticks and sends a byte at a time to the CPU, with a line that
// says one is there (/KON) and one that says it was taken (/KACK).
//
// How long it takes over a byte, a key's repeat and the click are estimates: see docs/jr200.md.
class KeyboardProcessor {
public:
  // The lines from the CPU, on the MN1271's port B.
  static constexpr std::uint8_t kAcknowledge = 0x01;
  static constexpr std::uint8_t kAsk = 0x02;      // /KTEST: send the character set, or later the sticks
  static constexpr std::uint8_t kPlainKeys = 0x80; // /KSTAT: high, CTRL makes control codes rather than BASIC's words

  explicit KeyboardProcessor(int clock_hz) : clock_hz_(clock_hz) {}

  void power_on(std::span<const std::uint8_t> characters, bool slow_tape);
  void sync_state(emu::StateArchive& archive);

  // The keys down in a frame, a set bit for each in the lines of key_codes(), and the joysticks' directions and
  // buttons, a set bit for each.
  void scan(std::span<const std::uint32_t> lines, std::uint8_t first_stick, std::uint8_t second_stick);
  void set_control(std::uint8_t lines);
  void run(int cycles);
  [[nodiscard]] int cycles_to_event() const;

  [[nodiscard]] std::uint8_t data() const { return data_; }
  [[nodiscard]] bool data_ready() const { return data_ready_; }
  [[nodiscard]] bool click() const { return click_; }

private:
  static constexpr std::size_t kQueueSize = 64;

  void send(std::uint8_t value);
  void type(std::uint8_t code, std::string_view word);
  [[nodiscard]] bool more() const { return character_ < end_of_characters() || queued_ > 0; }
  [[nodiscard]] std::size_t end_of_characters() const { return sending_characters_ ? characters_.size() + 1 : 0; }

  int clock_hz_;
  std::span<const std::uint8_t> characters_;
  bool slow_tape_ = false;

  bool characters_sent_ = false;
  bool sending_characters_ = false;
  std::size_t character_ = 0;
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::size_t first_ = 0;
  std::size_t queued_ = 0;
  int wait_ = 0; // cycles until the next byte
  std::uint8_t control_ = 0xFF;
  std::uint8_t data_ = 0;
  bool data_ready_ = false;

  std::uint8_t mode_ = 0; // the code of the key that chose it: letters, graphics or kana
  std::array<std::uint32_t, 8> down_{};
  int last_line_ = -1; // the key that repeats
  int last_bit_ = 0;
  std::uint8_t code_ = 0; // what it sends, for STICK
  int repeat_ = 0;        // frames until it does again
  std::array<std::uint8_t, 2> sticks_{0xFF, 0xFF};

  int click_edges_ = 0; // still to come
  int click_wait_ = 0;
  bool click_ = false;
};

} // namespace vitrine::cores::jr200
