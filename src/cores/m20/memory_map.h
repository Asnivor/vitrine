// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20.cpp (BSD-3-Clause, copyright-holders Christian Grossler)

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::m20 {

// Where the M20's address PROMs send the processor's addresses. The space is cut into blocks of 16K, of which a segment
// has four, and the processor's program and data accesses have a map each. The same memory shows up in several
// segments, so that a program can reach its own code as data.
//
// The motherboard has 128K, whose first 16K are the picture. Up to three cards add 32K or 128K each; the cards must all
// be of one size, which chooses the map.
class MemoryMap {
public:
  static constexpr std::size_t kBlockSize = 0x4000;
  static constexpr std::size_t kBlocks = 0x80 * 4;
  static constexpr std::size_t kRomBlock = 0x40000 / kBlockSize; // segment 4
  static constexpr std::int32_t kNothing = -1;

  // `size` in bytes: 128K, up to three times 32K more, or up to three times 128K more.
  explicit MemoryMap(std::size_t size);

  // Where in the memory a block is, or kNothing.
  [[nodiscard]] std::int32_t program(std::size_t block) const { return program_[block]; }
  [[nodiscard]] std::int32_t data(std::size_t block) const { return data_[block]; }

private:
  struct Entry {
    std::uint8_t first;  // block
    std::uint8_t count;  // of blocks that follow one another in the memory too
    std::int32_t program;
    std::int32_t data;
  };
  void add(const Entry& entry);

  std::array<std::int32_t, kBlocks> program_{};
  std::array<std::int32_t, kBlocks> data_{};
};

} // namespace vitrine::cores::m20
