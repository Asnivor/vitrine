// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::psx {
class Board;

// A PS-X EXE or PsyQ CPE. Decode and check every segment at insertion time.
// Only the byte copies and initial register writes happen at the BIOS shell.
class Program {
public:
  explicit Program(std::span<const std::uint8_t> bytes);
  void install(Board& board) const;
  static constexpr unsigned kShell = 0x80030000;

private:
  struct Segment {
    unsigned address;
    std::vector<std::uint8_t> bytes;
  };
  void cpe(std::span<const std::uint8_t> bytes);
  void exe(std::span<const std::uint8_t> bytes);
  void segment(unsigned address, std::span<const std::uint8_t> data);

  std::vector<Segment> segments_;
  std::array<unsigned, 32> registers_{};
  unsigned initialise_ = 0;
  unsigned pc_ = 0;
  unsigned zero_start_ = 0, zero_length_ = 0;
};

} // namespace vitrine::cores::psx
