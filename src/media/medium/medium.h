// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/contents/contents.h"
#include "media/filesystems/filing_system.h"
#include "media/registry/formats.h"
#include "media/volume/source.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::optical {
class CdImage;
}

namespace vitrine::media {

// A disk, or a partition of a hard disk, with what is on it.
struct Volume {
  std::string name; // "DH0"; empty for a disk that is one volume
  std::string type; // what the partition table calls it: "DOS\3", "FAT16"
  std::uint64_t offset = 0, size = 0;
  std::shared_ptr<const Source> source;
  std::unique_ptr<FilingSystem> files; // null: none Vitrine reads
};

// A file opened to be looked at. Nothing here changes it.
struct Medium {
  std::string name;
  std::uint64_t size = 0;
  std::vector<Match> matches;                            // what it could be, the likeliest first; empty: unknown
  std::optional<FluxLayout> layout;                      // the sectors a dump's tracks hold
  std::shared_ptr<const std::vector<std::uint8_t>> data; // the image itself, unless it is too large to hold
  std::shared_ptr<const Source> sectors;
  std::shared_ptr<const devices::optical::CdImage> disc; // a CD's, with its music
  const Format* inside = nullptr;                        // a hard disk's own kind, when the file wraps it in another
  std::uint64_t sector_bytes = 0, cylinder_bytes = 0;    // a PC-98 hard disk's, by its image's header
  std::vector<Volume> volumes;
  std::string problem;     // why it couldn't be opened further, for the user
  std::vector<Fact> facts; // what a file that is no disk, tape or CD says of itself

  [[nodiscard]] const Format* format() const { return matches.empty() ? nullptr : matches.front().format; }
};

// Finds out what it is and what is on it. Two formats whose size alone fits are told apart by which has files that make
// sense. Throws nothing for a damaged file: see `problem`.
[[nodiscard]] Medium open_medium(std::vector<std::uint8_t> data, std::string name);
// The same image with its sectors read from another source, which has them in the same order.
[[nodiscard]] Medium reopen(const Medium& like, std::shared_ptr<const Source> sectors);

// A file on disk, a large one read as it is needed. Throws std::runtime_error if it can't be read.
[[nodiscard]] Medium open_medium_file(const std::filesystem::path& path);

// Finds a file by its path in a volume ("S/Startup-Sequence", in any case); nullopt if it isn't there.
[[nodiscard]] std::optional<FileEntry> find_file(const FilingSystem& files, std::string_view path);

// The resource fork of a Macintosh's or an Apple IIGS's file, listed beside it in the same folder; nullptr if it has none.
[[nodiscard]] const FileEntry* resource_fork(std::span<const FileEntry> folder, const FileEntry& file);
// `name` made safe for this computer's folders: no separators, no reserved names, nothing that could leave the folder.
[[nodiscard]] std::string safe_file_name(std::string_view name);

} // namespace vitrine::media
