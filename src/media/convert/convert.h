// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A disk written in another format. Nothing is lost quietly: what was written is read back and compared with the disk
// it came from, and every difference is reported.

namespace vitrine::media {

// A format a disk can be written in.
struct Target {
  std::string_view id;        // "hfe", as Format's where there is one
  std::string_view extension; // "hfe"
  std::string_view name;      // "HFE"
  std::string_view note;      // what it is for or leaves out
};

[[nodiscard]] std::span<const Target> targets();
// Every format anything can be written in: disks, tapes, hard disks, then CDs.
[[nodiscard]] std::vector<const Target*> all_targets();
// By its id or its extension; null if disks aren't written in it.
[[nodiscard]] const Target* find_target(std::string_view name);

// Those that suit the disk: a Commodore 1541's recording fits none of the others, and theirs none of its.
[[nodiscard]] std::vector<const Target*> targets_for(const Medium& medium);

struct Conversion {
  std::vector<std::uint8_t> image; // empty if the format can't hold this disk at all, or if it is written by `write`
  std::function<void(std::ostream&)> write; // of one that may be larger than memory
  std::vector<std::string> losses; // what it leaves out, for the user; empty: everything is there
  std::string cue_tracks;          // a CD's: what its cue sheet says after the file's name; `image` is that file
  [[nodiscard]] bool possible() const { return !image.empty() || write != nullptr; }
  [[nodiscard]] std::string sheet(std::string_view file) const;
};

// The files to write for the user's choice of `path`: that one, and a cue sheet's .bin beside it.
struct OutputFile {
  std::filesystem::path path;
  std::vector<std::uint8_t> bytes;
  std::function<void(std::ostream&)> write; // instead of them
};
[[nodiscard]] std::vector<OutputFile> output_files(Conversion conversion, const std::filesystem::path& path);

// Throws std::runtime_error, with a message for the user, if the disk isn't of a kind this format is for.
[[nodiscard]] Conversion convert(const Medium& medium, const Target& target);

} // namespace vitrine::media
