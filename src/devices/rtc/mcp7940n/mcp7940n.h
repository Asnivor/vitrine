// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2021 Michael Steil
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45, src/rtc.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Microchip's MCP7940N: a clock and calendar on an I2C bus, with 64 bytes of memory that its battery keeps. It runs on
// the machine's time from a moment the machine gives, so a recording reads the same clock on every run. The bus is the
// machine's: it calls start() for each transfer addressed to the chip, then read() or write() for its bytes.
class Mcp7940n {
public:
  static constexpr std::uint8_t kAddress = 0x6F;

  explicit Mcp7940n(std::uint32_t cycles_per_second) : cycles_per_second_(cycles_per_second) {}

  struct Time {
    int year = 0; // since 2000
    int month = 1;
    int day = 1;
    int weekday = 1; // 1 to 7, from whichever day the software counts
    int hour = 0;
    int minute = 0;
    int second = 0;
  };
  // Sets the clock and starts it.
  void set_time(const Time& time);
  void advance(std::uint64_t cycles);

  void start(bool reading) { first_byte_ = !reading; }
  void write(std::uint8_t value);
  [[nodiscard]] std::uint8_t read();
  [[nodiscard]] std::uint8_t peek(int reg) const;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  void count_second();
  void write_register(int reg, std::uint8_t value);
  void step_pointer();

  std::uint32_t cycles_per_second_;
  std::uint64_t cycles_ = 0; // of this second
  Time time_;
  bool running_ = false;
  bool battery_ = true;
  bool twelve_hours_ = false;
  bool first_byte_ = false; // the next one written is a register's number
  int pointer_ = 0;
  std::array<std::uint8_t, 64> memory_{};
};

} // namespace vitrine::devices
