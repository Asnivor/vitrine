// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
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
  FirmwareManager(std::filesystem::path user_dir, std::filesystem::path bundled_dir);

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
  // A provider for one core's CoreCreateParams.
  [[nodiscard]] emu::FirmwareProvider provider(std::span<const emu::FirmwareRequirement> requirements);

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
  }

  [[nodiscard]] const std::filesystem::path& user_dir() const { return user_dir_; }
  [[nodiscard]] const std::filesystem::path& bundled_dir() const { return bundled_dir_; }

private:
  struct CachedHash {
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time;
    std::string sha1;
  };
  [[nodiscard]] std::string hash_of(const std::filesystem::path& path);

  std::filesystem::path user_dir_;
  std::filesystem::path bundled_dir_;
  std::map<std::string, std::filesystem::path> overrides_;
  std::map<std::filesystem::path, CachedHash> cache_;
  mutable std::mutex cache_mutex_;  // (sessions on several threads share a manager: the tests' surveys)
};

// The bundled firmware directory: `firmware/` beside the executable (Windows, portable) or in
// `../share/vitrine` (an installed Linux tree), else the source tree's (development builds).
[[nodiscard]] std::filesystem::path default_bundled_firmware_dir(const std::filesystem::path& executable_dir);

// "zx.rom48: ideal (bundled: firmware/zxspectrum/48.ROM)" - for logs and the CLI.
[[nodiscard]] std::string describe(const emu::FirmwareRequirement& requirement, const FirmwareResolution& r);

} // namespace vitrine::host
