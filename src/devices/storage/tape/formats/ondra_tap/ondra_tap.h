// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The Tesla Ondra's tapes, in the two forms its emulators keep. A TAP has the blocks that the ViLi system writes, each
// a header and up to 1024 bytes. A BIN, made for the OndraSD card reader, has the same program without the blocks:
// pieces of memory and where it starts.

// A file on a TAP: its blocks put together.
struct OndraTapFile {
  std::string name; // "GAME.K"
  std::vector<std::uint8_t> bytes;
  bool complete = false; // its last block is there
};
// Nothing where a block is cut short, has a wrong sum or isn't one.
[[nodiscard]] std::optional<std::vector<OndraTapFile>> read_ondra_tap_files(std::span<const std::uint8_t> file);

// What a program puts into memory. The files of kind K on a TAP have the same contents.
struct OndraProgram {
  struct Piece {
    std::uint16_t address = 0;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<Piece> pieces;
  std::optional<std::uint16_t> entry;
};
[[nodiscard]] std::optional<OndraProgram> read_ondra_program(std::span<const std::uint8_t> file);

// Whether a file of `size` bytes begins as one of these: from its first bytes alone, where the rest isn't at hand.
[[nodiscard]] bool begins_as_ondra_tap(std::span<const std::uint8_t> start);
[[nodiscard]] bool begins_as_ondra_program(std::span<const std::uint8_t> start, std::uint64_t size);

// The TAP that holds a program, under the name of its file.
[[nodiscard]] std::vector<std::uint8_t> ondra_tap_of_program(std::span<const std::uint8_t> program,
                                                             std::string_view name);

// The recording of either. Throws TapeFormatError for another file.
[[nodiscard]] std::vector<TapeBlock> read_ondra_tap(std::span<const std::uint8_t> file, std::string_view name);

} // namespace vitrine::devices
