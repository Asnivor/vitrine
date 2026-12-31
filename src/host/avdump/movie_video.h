// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/avdump/av_dump.h"
#include "host/session.h"
#include "host/video/picture_crop.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace vitrine::host {

// A movie recorded into a video on a machine of its own, a piece at a time, so that the user's machine stays as it is
// (a stretch of the session's timeline saved as a video).
class MovieVideo {
public:
  // Draws the picture some other way than the machine makes it (filmed again); its view is used before the next call.
  using Film = std::function<emu::VideoView(const emu::VideoView&)>;

  // `crop`: takes the borders off, or leaves the picture whole. Throws with a message for the user.
  MovieVideo(const emu::CoreFactory& factory, const emu::SettingsValues& settings, SessionOptions options, Movie movie,
             const MediaResolver& resolver, std::unique_ptr<AvDumper> dumper,
             std::optional<RecordingCrop> crop = std::nullopt, Film film = {});

  // Only this stretch of the movie goes into the video: from frame `from` up to `to` (not included; 0: to the end).
  void set_range(std::uint64_t from, std::uint64_t to);

  // Plays on for about this long (one frame at least). True once the video is finished.
  bool run(std::chrono::nanoseconds time);

  [[nodiscard]] std::uint64_t frames() const { return frames_; }
  [[nodiscard]] std::uint64_t length() const { return length_; }

private:
  Session session_;
  std::unique_ptr<AvDumper> dumper_;
  std::optional<RecordingCrop> crop_;
  Film film_;
  emu::InputFrame input_;
  std::uint64_t from_ = 0;
  std::uint64_t frames_ = 0;
  std::uint64_t length_ = 0;
  bool finished_ = false;
};

} // namespace vitrine::host
