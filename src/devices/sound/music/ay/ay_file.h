// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::ay {

// The ZXAYEMUL music file (Project AY's `.ay`): Z80 code and data blocks, with the entry points that
// play each song (docs/jukebox.md §3). Words are big-endian; every "pointer" in the file is a signed
// 16-bit offset from where the pointer itself sits.

struct Block {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> data;
};

struct Song {
  std::string name;
  std::uint16_t length_frames = 0;  // 0: unknown (play until silence)
  std::uint16_t fade_frames = 0;
  std::uint8_t hi_reg = 0, lo_reg = 0;  // every register pair starts as hi:lo
  std::uint16_t stack = 0;
  std::uint16_t init = 0;       // 0: the first block's address
  std::uint16_t interrupt = 0;  // 0: INIT installs its own IM 2 handler
  std::vector<Block> blocks;    // the first block is the one INIT defaults to
};

struct File {
  std::uint8_t file_version = 3;
  std::uint8_t player_version = 3;  // 3: full Z80 and the beeper
  std::string author;
  std::string misc;
  std::uint8_t first_song = 0;
  std::vector<Song> songs;
};

// Reads a file: nullopt with `error` set if it isn't a ZXAYEMUL file or its pointers leave the file.
// Like aylet, a block whose data runs past the file's end, or past 64K, is trimmed; one whose data
// pointer leaves the file is skipped.
[[nodiscard]] std::optional<File> parse(std::span<const std::uint8_t> bytes, std::string* error = nullptr);

// Writes a file. Songs that share a block (same address and bytes) share its data in the file, and
// block data goes on both sides of the tables, so about 64K of blocks can be laid out. nullopt with
// `error` set if a pointer can't reach its target (16-bit offsets: the blocks are too big to lay
// out), or there are no songs, or more than 256.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write(const File& file, std::string* error = nullptr);

// The player's 64K memory for a song, after the ZXAYEMUL procedure (docs/jukebox.md §3.3):
// &0000-&00FF RET, &0100-&3FFF &FF, the rest 0, &0038 EI, the start-up stub at &0000, then the
// blocks. `memory` must hold 65536 bytes.
void prepare_memory(const Song& song, std::span<std::uint8_t> memory);

} // namespace vitrine::devices::ay
