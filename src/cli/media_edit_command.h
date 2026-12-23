// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>
#include <vector>

namespace vitrine::cli {

// Copying from one image to another, and changing a tape's blocks (docs/media-library.md).
struct MediaEditOptions {
  std::string file;               // copied from, or the tape
  std::vector<std::string> which; // paths on it, or blocks' numbers from 1; and what else the action needs
  std::string to;                 // copied to; or the changed tape's new file (empty: over the old one)
  std::string folder;             // there
  int from_part = 0, part = 0;    // volumes, from 1; 0: the first with files
  bool blocks = false;            // copy a tape's blocks, not its files
  bool plan = false, allow_loss = false, json = false;
};

int copy_media(const MediaEditOptions& options);
// "blocks" lists them; "delete-blocks", "move-blocks" (the last number: before which), "fix-blocks", "pause-block" and
// "name-block" change them.
int tape_blocks(const std::string& action, const MediaEditOptions& options);

} // namespace vitrine::cli
