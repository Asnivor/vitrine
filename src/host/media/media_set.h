// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/media_files.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

class Session;

// Several tapes or disks chosen at once - a game's sides, a compilation's disks - put in a slot
// together (docs/media-queue.md, "Media sets"). The order is the media's own, from their names, not
// the order a file picker or a drop happened to give, so the same files always make the same queue:
// what a movie logs and a savestate checks.

// Name order as a person reads it: case aside, and runs of digits compared as numbers ("Disk 2"
// before "Disk 10"; "Side A" before "Side B").
[[nodiscard]] bool natural_less(std::string_view a, std::string_view b);
// Media in natural order of their names, then of their paths (so equal names still sort the same way).
void order_media(std::vector<MediaFile>& files);

struct MediaSetResult {
  std::size_t added = 0;         // new media in the queue (a file may give several entries: a disk's sides)
  std::size_t already = 0;       // chosen media that were already in the queue (same SHA-1), not added again
  std::string first;             // the name of the medium that went in (or would have, if only adding)
  std::vector<std::string> errors;  // files that could not be read, with why
  std::string companion;         // the cartridge put in for them (insert_game): "BASIC-I"
};

// Reads `paths` (files or zips) for `slot`, orders the media, and puts them in through the Session so
// a recording movie logs every step: each one not already in the queue is added, and unless
// `add_only` the first in order goes in (selected if it was already queued). A slot without a queue
// (a snapshot) takes only the first. Throws std::runtime_error if nothing usable was chosen.
MediaSetResult load_media_set(Session& session, std::size_t slot, std::span<const std::filesystem::path> paths,
                              bool add_only);

} // namespace vitrine::host
