// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Atmel's AT29C010A: 128K of flash memory that is written 128 bytes at a time and erases each page by itself
// (README.md). Times are in the host's clocks: each access says when it is, and nothing has to be ticked.
class At29c010 {
public:
  static constexpr std::uint32_t kSize = 0x20000;
  static constexpr std::uint32_t kPageSize = 128;
  static constexpr std::uint8_t kManufacturer = 0x1F; // Atmel
  static constexpr std::uint8_t kDevice = 0xD5;

  explicit At29c010(std::int64_t clocks_per_second);

  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::int64_t time);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value, std::int64_t time);
  void power_on();

  // The cells turned over: nought is an erased one. So a blank chip is all noughts, as a host's saves want it.
  [[nodiscard]] std::span<std::uint8_t> charges() { return charges_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Step : std::uint8_t { None, First, Second };    // of the unlock cycles
  enum class Work : std::uint8_t { None, Loading, Writing }; // on a page

  void settle(std::int64_t time);
  void command(std::uint8_t value);
  void load(std::uint32_t address, std::uint8_t value, std::int64_t time);

  std::int64_t load_gap_;   // after this without another byte the page is written
  std::int64_t write_time_; // of a page, or of the whole chip's erasure
  std::int64_t erase_time_;
  std::vector<std::uint8_t> charges_;

  Step step_ = Step::None;
  Work work_ = Work::None;
  bool identifies_ = false;
  bool erase_next_ = false;   // 80 was written: the next command may be 10
  bool unlocked_ = false;     // A0 was written: the next byte begins a page
  bool is_protected_ = false; // from the first A0 on a page needs one
  bool toggle_ = false;
  bool erases_all_ = false;
  std::uint32_t page_at_ = 0;
  std::array<std::uint8_t, kPageSize> page_{};
  std::uint8_t last_value_ = 0;
  std::int64_t due_ = 0;
};

} // namespace vitrine::devices
