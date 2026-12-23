// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::media {

enum class Kind : std::uint8_t { Disk, HardDisk, Cd, Tape, QuickDisk, Cartridge, Snapshot, Program, Music, Archive };
[[nodiscard]] std::string_view kind_name(Kind kind); // "disk"

// How sure an answer is, and so what may be done with it: only Signature and Contents are certain.
enum class Certainty : std::uint8_t {
  Possible,  // its size is right, but its name is another's
  Name,      // only its extension says so
  Size,      // its size and its extension are both right for it
  Contents,  // what is inside it holds together: a directory, a chain of blocks
  Signature, // the format's own mark is in it
};

// A format of file Vitrine knows.
struct Format {
  std::string_view id;   // "edsk"
  std::string_view name; // "Extended DSK"
  Kind kind = Kind::Disk;
  std::string_view extensions; // "dsk edsk": those it goes by
  std::string_view machines;   // "amstradcpc zxspectrum pcw": the cores that take it, where only some do
  // Whether these bytes are this format's: Signature, Contents or Size, or below zero for no. `data` is the file's
  // start (all of it, up to kProbeBytes) and `size` its whole size. Null: only the extension can say.
  int (*probe)(std::span<const std::uint8_t> data, std::uint64_t size) = nullptr;
  std::string_view reason; // what the probe found, for the user: "its header says so"
};

inline constexpr std::size_t kProbeBytes = 4u << 20;

struct Match {
  const Format* format = nullptr;
  Certainty certainty = Certainty::Name;
  std::string reason;
};

[[nodiscard]] std::span<const Format> formats();
[[nodiscard]] const Format* find_format(std::string_view id);

// What a file could be, the likeliest first; empty if nothing known. Never a guess passed off as certain: two answers
// of the same certainty are both there. `name`: the file's, whose extension decides between equals.
[[nodiscard]] std::vector<Match> identify(std::span<const std::uint8_t> data, std::uint64_t size,
                                          std::string_view name);

} // namespace vitrine::media
