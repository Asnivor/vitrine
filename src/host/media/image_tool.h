// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/convert/convert.h"
#include "media/edit/edit.h"
#include "media/edit/transfer.h"
#include "media/medium/medium.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

// The media tool's work with this computer's files (docs/media-library.md), for the command line and the screen alike:
// opening an image, or the one in a zip, saving what is on it, and changing it. No file that exists is ever replaced, but
// for an image whose changes are saved, and that is kept beside it as it was.

namespace vitrine::host {

// Windows takes a path over 260 characters only when it is marked as long: marks it.
[[nodiscard]] std::filesystem::path long_path(std::filesystem::path path);
[[nodiscard]] std::filesystem::path to_path(const std::string& utf8);
[[nodiscard]] std::string to_utf8(const std::filesystem::path& path);

// The image, or the one Vitrine is surest of in a zip. Throws std::runtime_error if it can't be read.
[[nodiscard]] media::Medium open_image(const std::filesystem::path& path);

struct SavedFile {
  std::filesystem::path path;
  std::uint64_t size = 0;
  std::string problem; // what is wrong with its contents, for the user; empty: nothing
};

// Saves a file, a folder and all in it, or (null) everything on the volume into `folder`, which is made if need be. A
// name already there gets a number: "GAME (2)". `saved` is called after each; false stops. Throws std::runtime_error if
// the folder can't be written to.
void save_files(const media::FilingSystem& files, const media::FileEntry* what, const std::filesystem::path& folder,
                const std::function<bool(const SavedFile&)>& saved);

// Writes a new file whole. Throws std::runtime_error if it exists or can't be written.
void save_new_file(const std::filesystem::path& path, std::span<const std::uint8_t> data);
void save_new_file(const media::OutputFile& file); // one that fails halfway is taken away again

// A file of this computer's, or a folder and all in it, read to be copied onto a medium (media/edit/transfer.h). Throws
// std::runtime_error.
[[nodiscard]] media::CopySource gather_from_disk(const std::filesystem::path& path);

// Puts a file, or a folder and all in it, on an image being changed, into `folder` there. Returns how many files.
int add_from_disk(media::ImageEdit& edit, std::size_t volume, const std::string& folder,
                  const std::filesystem::path& path);

// Writes a changed image over the one it was read from, which must still hold `before`; the first time, that is kept as
// "<name>.bak". The file is replaced whole or not at all. Throws std::runtime_error.
void save_over(const std::filesystem::path& path, std::span<const std::uint8_t> before,
               std::span<const std::uint8_t> after);
// Replaces a file-backed image by copying it beside itself and writing only its changed 128-byte units.
void save_over(const std::filesystem::path& path, std::shared_ptr<const media::Source> before,
               const media::EditSource::Units& changes);
// Copies a file-backed image to a new name and writes only its changed units.
void save_new_over(const std::filesystem::path& path, const std::filesystem::path& original,
                   std::shared_ptr<const media::Source> before, const media::EditSource::Units& changes);

// Up to `lines` lines of a file for the screen: its text, or its bytes in hexadecimal where it isn't text.
struct Preview {
  bool text = false;
  std::vector<std::string> lines; // UTF-8
};
[[nodiscard]] Preview preview(std::span<const std::uint8_t> data, std::size_t lines);

} // namespace vitrine::host
