// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>

namespace vitrine::cli {

// Checking, repairing and formatting an image, and whole folders of images at once (docs/media-library.md).
struct MediaJobOptions {
  std::string file; // the image, or a folder of them
  std::string to;   // the new image, or the results' folder
  std::string format, label;
  int part = 0; // the volume, from 1; 0: none was given
  bool allow_loss = false;
  bool json = false;
};

// check <image>; 1 if something is wrong with it
int check_image(const MediaJobOptions& options);
// repair <image> <new image>; 1 if something is left that can't be put right
int repair_image(const MediaJobOptions& options);
// format <image> --part N [--label NAME] [--to new image]
int format_partition(const MediaJobOptions& options);

[[nodiscard]] bool is_folder(const std::string& path);
// check, extract or convert, for every image in a folder; 1 if any failed, or a check found something wrong
int folder_job(const std::string& action, const MediaJobOptions& options);

} // namespace vitrine::cli
