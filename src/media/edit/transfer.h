// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/edit/edit.h"
#include "media/edit/tape_edit.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Files, folders and tape blocks copied from one open medium to another. The same work done as a trial says beforehand
// what each will be called there, what it loses and what can't go at all.
namespace vitrine::media {

// A file, or a folder with what is in it, read and held.
struct CopySource {
  FileEntry entry;
  FileData data;
  std::vector<CopySource> inside;
};
// Reads what is to be copied. Throws std::runtime_error if it is more than can be held.
[[nodiscard]] std::vector<CopySource> gather(const FilingSystem& from, std::span<const FileEntry> entries);

struct CopyItem {
  std::string name;    // where it comes from, with the folders it is in: "Tools/Disk"
  std::string becomes; // its name there; empty: it can't go
  bool folder = false;
  std::uint64_t size = 0;
  std::vector<std::string> lost; // what the other medium can't hold of it: "its date"
  std::string problem;           // why it can't go, or what is wrong with it: "its chain of sectors loops"
};
struct CopyReport {
  std::vector<CopyItem> items;
  int copied = 0, refused = 0;
  [[nodiscard]] bool loses() const; // anything, or has something wrong with it
};

enum class CopyMode : std::uint8_t { Trial, Do };

// Files into a folder of a disk (empty: the top), or onto a tape before a block. All of it is one step to undo. A file
// that can't go is left out and says why; the others go. `from`: the filing system they were gathered from, by name.
CopyReport copy_files(std::span<const CopySource> files, std::string_view from, ImageEdit& to, std::size_t volume,
                      std::string_view folder, CopyMode mode);
CopyReport copy_files(std::span<const CopySource> files, std::string_view from, TapeEdit& to, std::size_t at,
                      CopyMode mode);
// Blocks of a tape onto a tape, before the block at `at`.
CopyReport copy_blocks(std::span<const TapePiece> blocks, TapeEdit& to, std::size_t at, CopyMode mode);

} // namespace vitrine::media
