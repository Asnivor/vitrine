// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: HalfElf, Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/hrust.cpp (Hrust's packing)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A "Spectrum Prog" (.spg) for the ZX Evolution's TS-Configuration: a header of a kilobyte, then pieces of memory of
// up to 16K, plain or packed by MegaLZ or Hrust, as docs/Formats/SPGv1_0.txt and SPGv1_1.txt of the TS-Configuration's
// own repository describe them.
struct SpgProgram {
  struct Block {
    int page = 0; // of 16K
    std::size_t offset = 0;
    std::vector<std::uint8_t> data; // unpacked
    std::size_t packed = 0;         // its size in the file
  };

  std::string author;
  std::string version; // "1.0"
  std::string made;    // "2015-08-30", or nothing
  std::uint16_t start = 0;
  std::uint16_t stack = 0;
  std::uint8_t page = 0;  // at &C000 when it starts
  std::uint8_t speed = 0; // 0 to 2: 3.5, 7 or 14 MHz
  bool interrupts = false;
  std::vector<Block> blocks;
};

[[nodiscard]] bool is_spg(std::span<const std::uint8_t> image);
// Throws std::runtime_error with a message for the user.
[[nodiscard]] SpgProgram read_spg(std::span<const std::uint8_t> image);

// The two packings by themselves. They stop at their own end mark, at the end of `packed`, or after `most` bytes.
[[nodiscard]] std::vector<std::uint8_t> unpack_megalz(std::span<const std::uint8_t> packed, std::size_t most);
[[nodiscard]] std::vector<std::uint8_t> unpack_hrust(std::span<const std::uint8_t> packed, std::size_t most);

} // namespace vitrine::devices
