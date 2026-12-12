// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"
#include "jukebox/rip/ay_ripper.h"
#include "jukebox/rip/vgm_recorder.h"

#include <atomic>
#include <cstdint>
#include <optional>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::jukebox {

struct RipOptions {
  // The Spectrum model to load it on; empty: by the media (a +3 disk on the +3, a TR-DOS disk on
  // the Pentagon, a tape on the 128, which has the AY).
  std::string machine;
  std::uint32_t max_frames = 50 * 90;  // how long to let it run, looking (not counting the tape's loading)
  // Stop once this many tunes are found (0: run to max_frames).
  std::size_t stop_after = 1;
  host::SessionOptions session;  // firmware and messages
  std::function<void(const std::string&)> progress;
  // Every half second of the machine's time: frames run and tunes found so far.
  std::function<void(std::uint64_t frames, std::size_t tunes)> on_frames;
  const std::atomic<bool>* cancel = nullptr;  // set to stop early (with what was found so far)
  // Also record the sound chips as a VGM log and rip the music from it (VgmRecorder::rip): it then
  // runs to max_frames, for the loop to show. `vgm_tag` goes in the log.
  bool vgm = false;
  cores::vgm::Tag vgm_tag;
};

struct RipResult {
  std::string machine;
  std::vector<RippedTune> tunes;  // verified: the best PLAY on each tune's path, and how well it matches
  std::uint64_t frames = 0;
  std::optional<VgmRecorder::Rip> vgm;  // with RipOptions::vgm, if music was heard
};

// A VGM rip on any machine whose core logs its sound chips (the SAM Coupé, the CPC, the Spectrum):
// the medium inserted, the machine left to start it (a SAM boots its disk by itself), keys tried in
// turn while nothing sounds, the chips recorded to max_frames. `options.session` must be for that
// core. For the Spectrum, rip_media with `vgm` set loads it as the .ay ripper does.
[[nodiscard]] RipResult rip_vgm(const std::string& core_id, const std::filesystem::path& file, const RipOptions& options);


// Loads a tape, disk or snapshot into a ZX Spectrum, starts it (the 128's or +3's menu, LOAD "",
// TR-DOS's RUN), runs it unthrottled while an AyRipper watches, and checks each tune it finds by
// playing it back as an .ay (Method B, docs/jukebox.md §5.2). Throws if the file can't be loaded.
[[nodiscard]] RipResult rip_media(const std::filesystem::path& file, const RipOptions& options);
// The same for a medium already read (a running machine's: `name` gives its kind by extension).
[[nodiscard]] RipResult rip_image(const std::string& name, std::vector<std::uint8_t> image, const RipOptions& options);

// What rip_media takes: every Spectrum tape, disk and snapshot format, and zips of them (lower case,
// no dot).
[[nodiscard]] const std::vector<std::string>& scannable_extensions();

// A game on several media - a tape's two sides (two files, or a zip of both), several disks - each
// scanned on its own (side B is often a loader of its own: the 128K version, or the levels), and the
// tunes found merged, the same music found again dropped (remove_duplicates). Each tune says which
// medium it came from. `on_medium` is told as each starts (index, count, name).
[[nodiscard]] RipResult rip_media_set(const std::vector<std::filesystem::path>& files, const RipOptions& options,
                                      const std::function<void(std::size_t, std::size_t, const std::string&)>& on_medium = {});
// The same for media already read: name (its kind, by extension) and bytes.
struct NamedMedium {
  std::string name;
  std::vector<std::uint8_t> data;
};

[[nodiscard]] RipResult rip_images(std::vector<NamedMedium> media, const RipOptions& options,
                                   const std::function<void(std::size_t, std::size_t, const std::string&)>& on_medium = {});

// The same for media already read (a running machine's), the first inserted and the rest queued.
[[nodiscard]] RipResult rip_vgm_images(const std::string& core_id, std::vector<NamedMedium> media, const RipOptions& options);

// Whether a medium is the CPC's: a .cdt tape, a .cpr cartridge, or a disc whose first track is numbered
// as the CPC's formats number theirs (&C1-&C9, &41-&49) rather than the +3's (1-9). The two share their
// disc image formats.
[[nodiscard]] bool is_cpc_medium(const std::string& name, std::span<const std::uint8_t> bytes);
// The same for a file (in a zip: any of its entries).
[[nodiscard]] bool is_cpc_path(const std::filesystem::path& file);
// Whether a medium is the BBC Micro's: a DFS disc (.ssd, .dsd) or a UEF tape. (Its music is the SN76489's,
// ripped as a VGM log.)
[[nodiscard]] bool is_bbc_medium(const std::string& name);
// The same for a file (in a zip: any of its entries).
[[nodiscard]] bool is_bbc_path(const std::filesystem::path& file);
// A Memotech MTX tape (.mtx) or program (.run), ripped on an MTX as a VGM log (its SN76489A).
[[nodiscard]] bool is_mtx_medium(const std::string& name);
[[nodiscard]] bool is_mtx_path(const std::filesystem::path& file);

// Writes the tunes that can be an .ay (one bank, and played back the same) as <dir>/<game>.ay.
// nullopt, with `why`, if there are none or the file can't be written.
[[nodiscard]] std::optional<std::filesystem::path> export_tunes(const RipResult& result, const std::string& game,
                                                                const std::filesystem::path& dir,
                                                                std::string* why = nullptr);

} // namespace vitrine::jukebox
