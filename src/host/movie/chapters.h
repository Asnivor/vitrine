// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// A place in a movie with a name, which the videos made of it have as a chapter.
struct Chapter {
  std::uint64_t frame = 0;
  std::string title;

  friend bool operator==(const Chapter&, const Chapter&) = default;
};

// As a movie keeps them (Chapters.txt): a line for each, its frame and its title with a tab between.
[[nodiscard]] std::string chapters_text(std::span<const Chapter> chapters);
[[nodiscard]] std::vector<Chapter> parse_chapters_text(std::string_view text);

// Puts one in its place in the order, instead of any at the same frame. A title left out becomes "Chapter 3". Returns
// where it is now.
std::size_t add_chapter(std::vector<Chapter>& chapters, std::uint64_t frame, std::string title = {});

// A chapter of a video, in milliseconds from its start.
struct VideoChapter {
  std::uint64_t start_ms = 0;
  std::uint64_t end_ms = 0;
  std::string title;

  friend bool operator==(const VideoChapter&, const VideoChapter&) = default;
};

// Those of a video made of the movie's frames `from` up to `to`, without a gap: what comes before the first one is
// called "Start", and a video that begins within a chapter begins with that chapter's title.
[[nodiscard]] std::vector<VideoChapter> video_chapters(std::span<const Chapter> chapters, std::uint64_t from,
                                                       std::uint64_t to, Rational rate);

// The same as ffmpeg reads them, `skip_ms` into the video.
[[nodiscard]] std::string ffmpeg_metadata(std::span<const VideoChapter> chapters, std::uint64_t skip_ms = 0);
// "0:00 Start" and so on, a line for each: what a video site makes chapters of when it is in the description.
[[nodiscard]] std::string chapter_list(std::span<const VideoChapter> chapters);
// Puts that list beside a video, as <video>.chapters.txt; nothing without chapters.
void save_chapter_list(const std::filesystem::path& video, std::span<const VideoChapter> chapters);

// "1:02:03" or "2:03" as a frame, or a frame's number by itself. Nothing when it is neither.
[[nodiscard]] std::optional<std::uint64_t> chapter_frame(std::string_view text, Rational rate);
[[nodiscard]] std::string chapter_time(std::uint64_t ms);

} // namespace vitrine::host
