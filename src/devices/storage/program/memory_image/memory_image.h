// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// Bytes and the place in memory they go to.
struct MemoryBlock {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> data;
};

// What a listing of a program in hexadecimal holds: its blocks, neighbouring records joined, and where it starts if
// the file says.
struct MemoryImage {
  std::vector<MemoryBlock> blocks;
  std::optional<std::uint16_t> start;

  [[nodiscard]] std::size_t size() const;
};

// Intel HEX: ":" and records with a length, an address, a type, the bytes and a checksum.
[[nodiscard]] bool is_intel_hex(std::span<const std::uint8_t> file);
// MOS Technology's paper tape format, which the KIM-1's, the SYM-1's and the AIM-65's monitors punch and read: ";" and
// records with a length, an address, the bytes and a sixteen-bit checksum.
[[nodiscard]] bool is_mos_paper_tape(std::span<const std::uint8_t> file);
// An address and bytes to a line, as a monitor or a listing prints them: "0200: A9 00 85 F1" or "0200 A9 00".
[[nodiscard]] bool is_hex_dump(std::span<const std::uint8_t> file);

// Any of the three, by what the file looks like. Throws std::runtime_error for a broken record, a wrong checksum, or a
// file with no bytes in it.
[[nodiscard]] bool is_memory_image(std::span<const std::uint8_t> file);
[[nodiscard]] MemoryImage read_memory_image(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
