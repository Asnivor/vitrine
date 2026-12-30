// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// What to type for a Jupiter Ace's tape. LOAD wants the file's exact name, and a word of the program starts it.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

struct AceTapeFile {
  bool dictionary = false; // words, for LOAD; else bytes, for BLOAD
  std::string name;
  std::uint16_t start = 0;     // where it loads
  std::uint16_t last_word = 0; // a dictionary's last word: the address of its name's length
  std::vector<std::uint8_t> data;
  int ends = 0; // the second of the tape it is over by
};

// The files on a .tap, a .wav or a .csw, in their order. None if it can't be read.
[[nodiscard]] std::vector<AceTapeFile> ace_tape_files(std::span<const std::uint8_t> image);

// The typist's script for the first of them. Its word is one that no other word uses: called after the file, or GO, RUN
// and the like, or else the last defined. A file "gr" or "graphics" has a game's characters alone: its word makes them,
// and the next dictionary is the game.
[[nodiscard]] std::string ace_tape_script(std::span<const AceTapeFile> files);

} // namespace vitrine::host
