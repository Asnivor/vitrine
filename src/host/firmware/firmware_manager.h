// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/screen_artwork/artwork_files.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vitrine::host {

// Where a firmware requirement was satisfied from, and how well (plan §14.1).
struct FirmwareResolution {
  enum class Source { None, Override, User, Bundled };
  Source source = Source::None;
  std::filesystem::path path;
  std::string sha1;
  // The matching known dump, if the file is one; an override with an unknown hash has none.
  std::optional<emu::KnownDump> dump;

  [[nodiscard]] bool found() const { return source != Source::None; }
};

// Resolves the firmware a core declares, by SHA-1, from (in order): an explicit file the user
// chose, the user firmware directory, and the bundled firmware directory shipped with Vitrine. The
// best status wins, and a user file beats a bundled one of the same status. Only files whose size
// matches a known dump are hashed (as BizHawk does); hashes are cached by path, size and time.
class FirmwareManager {
public:
  // `artwork_dir`: the screen artwork; "screen-artwork" beside `user_dir` if it is empty.
  FirmwareManager(std::filesystem::path user_dir, std::filesystem::path bundled_dir,
                  std::filesystem::path artwork_dir = {});

  // An explicit file for a requirement (empty path clears it).
  void set_override(const std::string& firmware_id, std::filesystem::path path);
  [[nodiscard]] const std::map<std::string, std::filesystem::path>& overrides() const { return overrides_; }

  [[nodiscard]] FirmwareResolution resolve(const emu::FirmwareRequirement& requirement);
  // Many at once, in their order: the folders are walked once for them all (every machine's ROMs one by one walk
  // thousands of files hundreds of times, which froze the firmware page). Any thread may call it, and any thread may
  // watch the progress or set `stop`, which gives it up part done.
  struct Progress {
    std::atomic<int> files{0};  // read so far
    std::atomic<int> total{0};  // to read; 0 until the folders have been walked
    std::atomic<bool> stop{false};
  };
  [[nodiscard]] std::vector<FirmwareResolution> resolve_all(std::span<const emu::FirmwareRequirement> requirements,
                                                            Progress* progress = nullptr);
  // The bytes of a resolved requirement, or nullopt.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> load(const emu::FirmwareRequirement& requirement);
  // A provider for one core's CoreCreateParams. A machine asks for its ROMs one after another, so the requests of one
  // second share a walk through the folders.
  [[nodiscard]] emu::FirmwareProvider provider(std::span<const emu::FirmwareRequirement> requirements);

  // The same for a core with its games' screen artwork as well (emu::kArtworkFile).
  [[nodiscard]] emu::FirmwareProvider provider(const emu::CoreFactory& core);
  [[nodiscard]] ArtworkFiles& artwork() { return artwork_; }

  // The subchannel file (.sbi, .lsd) of a copy-protected disc, anywhere in the two folders, by the disc's names, the
  // surest first (emu::kSubcodeFirmware). A file is a disc's when it is called as the disc is, or has its serial number
  // in its name in any usual way: "SLES-02965", "SLES_029.65", "Game [SLES-02965]". A serial with a date after it is
  // one pressing's: "SCES-02835 20001012".
  [[nodiscard]] static std::optional<std::vector<std::uint8_t>>
  find_subcode(std::span<const std::filesystem::path> folders, std::string_view names);

  // Which of these requirements a file is a known dump of, if any (hashing it only if its size
  // matches one).
  struct Identified {
    const emu::FirmwareRequirement* requirement = nullptr;
    emu::KnownDump dump;
  };
  [[nodiscard]] std::optional<Identified> identify(const std::filesystem::path& file,
                                                   std::span<const emu::FirmwareRequirement> requirements);
  // Copies a file into the user directory (keeping its name) and returns where it went.
  std::filesystem::path import(const std::filesystem::path& file);
  // Forgets cached hashes (after files change outside Vitrine).
  void rescan() {
    const std::lock_guard lock(cache_mutex_);
    cache_.clear();
    recent_ = {};
  }

  [[nodiscard]] const std::filesystem::path& user_dir() const { return user_dir_; }
  [[nodiscard]] const std::filesystem::path& bundled_dir() const { return bundled_dir_; }

private:
  struct CachedHash {
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time;
    std::string sha1;
  };
  // A file in one of the two folders, as the folder's own list has it.
  struct Listed {
    FirmwareResolution::Source source = FirmwareResolution::Source::None;
    std::filesystem::path path;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time;
  };
  using Listing = std::map<std::uintmax_t, std::vector<Listed>>; // by size; the user's files come first
  [[nodiscard]] std::string hash_of(const std::filesystem::path& path);
  [[nodiscard]] std::string hash_of(const Listed& file);
  [[nodiscard]] std::shared_ptr<const Listing> list_files() const;
  [[nodiscard]] std::shared_ptr<const Listing> recent_files();
  [[nodiscard]] std::vector<FirmwareResolution> resolve_from(const std::shared_ptr<const Listing>& listing,
                                                             std::span<const emu::FirmwareRequirement> requirements,
                                                             Progress* progress);
  [[nodiscard]] static std::optional<std::vector<std::uint8_t>> read(const FirmwareResolution& found);

  std::filesystem::path user_dir_;
  std::filesystem::path bundled_dir_;
  ArtworkFiles artwork_;
  std::map<std::string, std::filesystem::path> overrides_;
  std::unordered_map<std::filesystem::path::string_type, CachedHash> cache_; // (comparing two paths is slow)
  std::shared_ptr<const Listing> recent_;
  std::chrono::steady_clock::time_point recent_since_;
  mutable std::mutex cache_mutex_;  // (sessions on several threads share a manager: the tests' surveys)
};

// The bundled firmware directory: `firmware/` beside the executable (Windows, portable) or in
// `../share/vitrine` (an installed Linux tree), else the source tree's (development builds).
[[nodiscard]] std::filesystem::path default_bundled_firmware_dir(const std::filesystem::path& executable_dir);

// "zx.rom48: ideal (bundled: firmware/zxspectrum/48.ROM)" - for logs and the CLI.
[[nodiscard]] std::string describe(const emu::FirmwareRequirement& requirement, const FirmwareResolution& r);

} // namespace vitrine::host
