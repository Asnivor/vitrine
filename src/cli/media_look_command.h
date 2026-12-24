// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>
#include <vector>

namespace vitrine::cli {

// A closer look at an image: its tracks, its bytes, searching and comparing (docs/media-library.md).
struct MediaLookOptions {
  std::string file;
  std::vector<std::string> what; // a file on it, what to look for or to write, the other image: by the action
  std::string at, count;         // a place, "512" or "&200"; how many bytes
  std::string to;                // a new file
  int part = 0;                  // the volume, from 1; 0: the first with files
  bool block = false;            // `what` is a tape's block, by its number from 1
  bool json = false;
};

// map <image> [--to new.png]: the tracks and sectors, or a picture of the disk with them
// bytes <image> [file on it] [--at place] [--count n]
// write-bytes <image> [file on it] <bytes> --at place
// find <image> <text or bytes>
// sound <tape> [a block's number] [--to new.wav]
// view <image> <file on it> [a way to see it] [--to new file]
// compare <image> <image> [a file on both, or one on each]
int look_at_media(const std::string& action, const MediaLookOptions& options);

} // namespace vitrine::cli
