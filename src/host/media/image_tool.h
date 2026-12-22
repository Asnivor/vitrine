// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

// The media tool's work with this computer's files (docs/media-library.md), for the command line and the screen alike:
// opening an image, or the one in a zip, and saving what is on it. No file that exists is ever replaced.

namespace vitrine::host {

// Windows takes a path over 260 characters only when it is marked as long: marks it.
[[nodiscard]] std::filesystem::path long_path(std::filesystem::path path);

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

// Up to `lines` lines of a file for the screen: its text, or its bytes in hexadecimal where it isn't text.
struct Preview {
  bool text = false;
  std::vector<std::string> lines; // UTF-8
};
[[nodiscard]] Preview preview(std::span<const std::uint8_t> data, std::size_t lines);

} // namespace vitrine::host
