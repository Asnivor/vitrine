// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"
#include "jukebox/rip/ay_ripper.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

struct RipOptions {
  // The Spectrum model to load it on; empty: by the media (a +3 disk on the +3, a TR-DOS disk on
  // the Pentagon, a tape on the 128, which has the AY).
  std::string machine;
  std::uint32_t max_frames = 50 * 90;  // how long to let it run, looking
  // Stop once this many tunes are found (0: run to max_frames).
  std::size_t stop_after = 1;
  host::SessionOptions session;  // firmware and messages
  std::function<void(const std::string&)> progress;
};

struct RipResult {
  std::string machine;
  std::vector<RippedTune> tunes;  // verified: the best PLAY on each tune's path, and how well it matches
  std::uint64_t frames = 0;
};

// Loads a tape, disk or snapshot into a ZX Spectrum, starts it (the 128's or +3's menu, LOAD "",
// TR-DOS's RUN), runs it unthrottled while an AyRipper watches, and checks each tune it finds by
// playing it back as an .ay (Method B, docs/jukebox.md §5.2). Throws if the file can't be loaded.
[[nodiscard]] RipResult rip_media(const std::filesystem::path& file, const RipOptions& options);

} // namespace vitrine::jukebox
