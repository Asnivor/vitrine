// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

// Savestate files (plan §8.1): a zip laid out like BizHawk's .State, so tools that understand
// BizHawk containers can open it:
//
//   BizState 1.0        "3"  - BizHawk's container marker/version
//   BizVersion.txt      "Vitrine <version>"
//   Core.bin.zst        the session state (Session::save_state), zstd, stored
//   SyncSettings.json   canonical sync settings - a mismatch rejects the load
//   Framebuffer.png     the picture at save time (thumbnails; shown again on load)
//   Info.json           Vitrine extra: core, frame, time saved, media - for slot pickers
//
// The core lump is Vitrine's own format: states never load into BizHawk cores or vice versa.

struct SavestateInfo {
  std::string core;
  std::uint64_t frame = 0;
  std::string saved_at;  // ISO 8601, UTC
  std::string media;     // name of the first inserted medium, or empty
  std::string emulator;  // "Vitrine 0.1.0-dev.2611+563e707dc"
};

// Builds a savestate file in memory.
[[nodiscard]] std::vector<std::byte> write_savestate(Session& session);

struct LoadedSavestate {
  SavestateInfo info;
  std::vector<std::byte> framebuffer_png;  // empty if the file had none
  std::vector<std::string> warnings;       // e.g. saved by a different Vitrine version
};

// Validates and loads a savestate file into the session. Throws emu::StateError with a message fit
// for the user if it is not a state, is for another core, or was saved with different sync settings;
// the session is unchanged on failure.
LoadedSavestate read_savestate(Session& session, std::span<const std::byte> file);

// Just the summary, without loading (nullopt if the file is unreadable).
[[nodiscard]] std::optional<SavestateInfo> peek_savestate(std::span<const std::byte> file,
                                                          std::vector<std::byte>* framebuffer_png = nullptr);

// Files on disk. Saving keeps the previous file as <name>.bak.
void save_state_file(Session& session, const std::filesystem::path& path);
LoadedSavestate load_state_file(Session& session, const std::filesystem::path& path);
[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path);
// Writes a file beside `path` first and then puts it in its place, so that stopping part-way leaves the old one whole.
void replace_file(const std::filesystem::path& path, std::span<const std::byte> data);

} // namespace vitrine::host
