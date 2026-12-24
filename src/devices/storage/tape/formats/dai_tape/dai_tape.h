// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The DAI's `.dai`: the bytes of a file on its cassettes, with no timing. A type byte ('0' a BASIC program, '1' memory,
// '2' an array) is followed by the name and two parts, each its length (high byte first), a check, its bytes and a
// check. The parts of a BASIC program are its text and its symbol table, those of memory where it goes (low byte first)
// and the bytes.
struct DaiFile {
  enum class Kind : std::uint8_t { Basic = '0', Memory = '1', Array = '2' };

  Kind kind = Kind::Basic;
  std::string name;
  std::vector<std::uint8_t> first;
  std::vector<std::uint8_t> second;
  int bad_checks = 0;
  bool cut_short = false; // the image ends before the file does
  std::size_t begin = 0;  // where it is in the image
  std::size_t end = 0;

  // Where a memory file goes.
  [[nodiscard]] std::optional<std::uint16_t> address() const {
    if (kind != Kind::Memory || first.size() < 2) {
      return std::nullopt;
    }
    return static_cast<std::uint16_t>(first[0] | first[1] << 8);
  }
};

[[nodiscard]] std::uint8_t dai_tape_check(std::span<const std::uint8_t> bytes);

[[nodiscard]] bool is_dai_tape(std::span<const std::uint8_t> image);
// The files of an image, usually one.
[[nodiscard]] std::vector<DaiFile> dai_tape_files(std::span<const std::uint8_t> image);

// The signal the machine's ROM writes, one block for each file. Throws TapeFormatError if there is no file in it.
[[nodiscard]] std::vector<TapeBlock> read_dai_tape(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
