// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"
#include "jukebox/rip/ay_ripper.h"

#include <atomic>
#include <cstdint>
#include <optional>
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
  // Every half second of the machine's time: frames run and tunes found so far.
  std::function<void(std::uint64_t frames, std::size_t tunes)> on_frames;
  const std::atomic<bool>* cancel = nullptr;  // set to stop early (with what was found so far)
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
// The same for a medium already read (a running machine's: `name` gives its kind by extension).
[[nodiscard]] RipResult rip_image(const std::string& name, std::vector<std::uint8_t> image, const RipOptions& options);

// What rip_media takes: every Spectrum tape, disk and snapshot format, and zips of them (lower case,
// no dot).
[[nodiscard]] const std::vector<std::string>& scannable_extensions();

// Writes the tunes that can be an .ay (one bank, and played back the same) as <dir>/<game>.ay.
// nullopt, with `why`, if there are none or the file can't be written.
[[nodiscard]] std::optional<std::filesystem::path> export_tunes(const RipResult& result, const std::string& game,
                                                                const std::filesystem::path& dir,
                                                                std::string* why = nullptr);

} // namespace vitrine::jukebox
