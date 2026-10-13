// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::plus3dos {

// Writing +3DOS disks: a standard +3 disk (40 tracks, one side, nine 512-byte sectors numbered 1-9,
// one reserved track, 1K blocks, 64 directory entries - what +3 BASIC's FORMAT makes), with files
// carrying their +3DOS headers, saved as an extended .dsk. For the tape-to-disk tool; the reading
// side is floppy/analysis.

enum class FileType : std::uint8_t { Basic = 0, NumberArray = 1, CharacterArray = 2, Code = 3 };

struct File {
  std::string name;  // as it goes in the directory: up to 8.3, any case (made upper case)
  FileType type = FileType::Code;
  std::vector<std::uint8_t> data;
  // As a tape header's: BASIC - the autostart line (32768 or more: none) and the program's length
  // without its variables; CODE - the load address and (unused) 32768.
  std::uint16_t param1 = 0;
  std::uint16_t param2 = 0;
};

// The bytes free on an empty disk for files (their headers included).
inline constexpr int kCapacity = 173 * 1024;

// The disk with `files` on it, as an extended .dsk image. Throws std::runtime_error if they don't
// fit or a name is repeated.
[[nodiscard]] std::vector<std::uint8_t> make_disk(const std::vector<File>& files);

// A name a +3 directory takes (8.3, upper case, the characters CP/M allows), made from a tape's
// 10-character name, and unique among `used` (which it is added to): "Robocop  2" -> "ROBOCOP2".
[[nodiscard]] std::string directory_name(std::string_view tape_name, std::set<std::string>& used);

// The 128-byte +3DOS header for a file of `data_length` bytes.
[[nodiscard]] std::vector<std::uint8_t> header(FileType type, std::size_t data_length, std::uint16_t param1,
                                               std::uint16_t param2);

} // namespace vitrine::devices::plus3dos
