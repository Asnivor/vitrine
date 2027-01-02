// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/movie/chapters.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

// A media change recorded in a movie: Vitrine boots machines empty and media goes in afterwards
// (plan §7), so the movie says when, where and exactly what (by SHA-1).
// Insert is Add then Select of the new entry; Eject is Select of nothing. Add, Select and Remove
// edit the slot's queue (docs/media-queue.md).
struct MediaEvent {
  // Seek winds a slot's medium to a position (a tape's block); it is input, not part of the queues.
  // WriteProtect sets the inserted medium's write-protect tab (index 1) or clears it (0).
  enum class Action { Insert, Eject, Add, Select, Remove, Seek, WriteProtect };
  std::uint64_t frame = 0;
  Action action = Action::Insert;
  std::size_t slot = 0;
  std::string sha1;  // insert only
  std::string name;
  std::string path;  // where it was loaded from; a hint for finding it again
  int index = -1;    // Select (-1: eject) and Remove: the queue entry; Seek: the position;
                     // WriteProtect: 1 protected, 0 writable

  friend bool operator==(const MediaEvent&, const MediaEvent&) = default;
};

// A Vitrine movie (.vtm, plan §8.3). Structured like a BizHawk .bk2 - a zip of Header.txt,
// Input Log.txt, SyncSettings.json, Comments.txt, Subtitles.txt and an optional anchor state - plus
// Media.txt and, with chapters, Chapters.txt. It deliberately has its own extension: it is not a BizHawk movie and
// never plays there.
class Movie {
public:
  static constexpr std::string_view kExtension = ".vtm";
  static constexpr std::string_view kMovieVersion = "Vitrine v1";

  // Header keys, in BizHawk's spelling.
  [[nodiscard]] std::string header(std::string_view key) const;
  void set_header(std::string_view key, std::string value);
  [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& headers() const { return headers_; }

  std::string sync_settings;       // canonical JSON
  std::string log_key;
  std::vector<std::string> frames; // input log lines; index = frame number
  std::vector<std::string> comments;
  std::vector<MediaEvent> media;
  std::vector<Chapter> chapters;                       // in order; no part of the play itself
  std::optional<std::vector<std::byte>> anchor_state;  // Session state; absent = from power-on

  [[nodiscard]] std::uint64_t rerecords() const;
  void set_rerecords(std::uint64_t n);

  [[nodiscard]] std::vector<std::byte> to_bytes() const;
  // Throws std::runtime_error with a user-facing message.
  [[nodiscard]] static Movie from_bytes(std::span<const std::byte> data);
  void save(const std::filesystem::path& path) const;  // atomic, previous kept as .bak
  [[nodiscard]] static Movie load(const std::filesystem::path& path);

  // The input log as BizHawk writes it: [Input], LogKey:, the frames, [/Input]. Savestates taken
  // mid-movie carry the whole log, as in BizHawk.
  [[nodiscard]] std::string input_log_text() const;
  // Parses an input log (as written by input_log_text, optionally preceded by "Frame N").
  // Returns the frame number if present.
  static std::optional<std::uint64_t> parse_input_log(std::string_view text, std::string& log_key,
                                                      std::vector<std::string>& frames);

  [[nodiscard]] std::string media_text() const;
  static std::vector<MediaEvent> parse_media_text(std::string_view text);

private:
  std::vector<std::pair<std::string, std::string>> headers_;
};

} // namespace vitrine::host
