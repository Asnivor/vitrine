// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/devices/machine/ie15.cpp and ie15.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/ie15/ie15.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::dvk {

// The 15IE-00-013 (15ИЭ-00-013), the terminal on the desk beside a DVK-1 or DVK-2: a VT52 with Cyrillic, a status line
// at the top and a beeper. Its processor also makes the picture: before each line of dots it says where in the 4K of
// memory the line's 80 characters are, which is how the text scrolls and how the cursor gets under a character.
class Ie15Terminal {
public:
  static constexpr int kClockHz = 3'080'000; // the 15.4 MHz of the dots, a fifth
  static constexpr int kFrameClocks = kClockHz / 50;
  static constexpr int kColumns = 80;
  static constexpr int kRows = 25; // the first is the status line
  static constexpr int kCellWidth = 10;
  static constexpr int kCellHeight = 11;
  static constexpr int kWidth = kColumns * kCellWidth;
  static constexpr int kHeight = kRows * kCellHeight;
  static constexpr std::size_t kProgramSize = 0x1000;
  static constexpr std::size_t kCharactersSize = 0x800;
  static constexpr std::uint16_t kKeypadKey = 0x100; // with a key's code: it is on the keypad or among the cursor's

  Ie15Terminal(std::span<const std::uint8_t> program, std::span<const std::uint8_t> characters);
  Ie15Terminal(const Ie15Terminal&) = delete;
  Ie15Terminal& operator=(const Ie15Terminal&) = delete;

  void power_on();
  // The clock is the processor's, from the start.
  void run_to(std::int64_t clock);

  // A character has come from the computer.
  void receive(std::uint8_t value);
  // One that has gone to it since the last call, or -1.
  int take_sent();
  // The keyboard: a key is taken only when the last has been read.
  [[nodiscard]] bool takes_key() const { return !key_waits_; }
  void receive_key(std::uint16_t key);
  void set_setup(bool on) { setup_ = on; }
  // Which half of the keyboard the program has chosen.
  [[nodiscard]] bool latin() const { return latin_; }
  // The beeper's line.
  [[nodiscard]] bool sound() const;

  // The dots, one byte each, 0 or 1.
  void draw(std::span<std::uint8_t> dots) const;
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  using Processor = devices::Ie15<Ie15Terminal>;
  friend Processor;

  // ---- the processor's side ----
  [[nodiscard]] std::uint8_t fetch(std::uint16_t address) const { return program_[address]; }
  std::uint8_t input(int port);
  void output(int port, std::uint8_t value);
  [[nodiscard]] bool flag(int number) const;
  void set_flag(int number, bool on);

  void move_pointer(int address);
  void begin_line();

  static constexpr std::size_t kMemorySize = 0x1000;

  std::array<std::uint8_t, kProgramSize> program_{};
  std::array<std::uint8_t, kCharactersSize> characters_{};
  std::array<std::uint8_t, kMemorySize> memory_{};
  // What each line of dots shows: where its characters are, and the bits below.
  std::array<std::uint16_t, kHeight> lines_{};
  Processor cpu_{*this};

  std::int64_t clock_ = 0;
  std::int64_t sent_at_ = -1; // when the character will have gone, or -1
  int line_ = 0;              // of the picture, with its margins
  int line_clock_ = 0;
  std::uint32_t frame_ = 0;
  int beep_ = 0; // clocks left
  std::uint16_t pointer_ = 0; // the processor's into the memory
  std::uint16_t shown_ = 0;   // the picture's
  bool half_written_ = false; // a character takes two writes
  bool picture_ = false;
  bool cursor_ = false;
  bool short_beep_ = false;
  bool no_status_ = false;
  bool latin_ = false;
  bool marker_ = false; // the dots' line is one of the three under the characters
  bool received_ = false;
  std::uint8_t from_line_ = 0;
  std::uint8_t to_line_ = 0;
  bool key_waits_ = false;
  std::uint16_t key_ = 0;
  bool setup_ = false;
};

} // namespace vitrine::cores::dvk
