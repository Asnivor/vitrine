// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace vitrine::host {

// An ffmpeg to dump video with: the one download_ffmpeg put in `folder`, else one on the PATH. Empty if there is none.
[[nodiscard]] std::string find_ffmpeg(const std::filesystem::path& folder);

// Whether download_ffmpeg has a build for this system (Windows; elsewhere the system's own packages have it).
[[nodiscard]] bool ffmpeg_download_available();
// The size of that download in megabytes, and where it comes from: for asking the user.
inline constexpr int kFfmpegDownloadMegabytes = 119;
inline constexpr const char* kFfmpegDownloadSite = "github.com/GyanD/codexffmpeg";

struct DownloadProgress {
  std::atomic<std::uint64_t> received{0}; // bytes
  std::atomic<bool> cancel{false};
};
// Downloads one known build of ffmpeg, checks it against its published SHA-256, and puts ffmpeg.exe in `folder`.
// Blocks: run it on a thread of its own. Throws std::runtime_error with a message for the user.
void download_ffmpeg(const std::filesystem::path& folder, DownloadProgress* progress = nullptr);

} // namespace vitrine::host
