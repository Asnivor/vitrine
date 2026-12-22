// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/avdump/movie_video.h"

#include "host/video/picture_crop.h"

#include <utility>

namespace vitrine::host {

MovieVideo::MovieVideo(const emu::CoreFactory& factory, const emu::SettingsValues& settings, SessionOptions options,
                       Movie movie, const MediaResolver& resolver, std::unique_ptr<AvDumper> dumper,
                       std::optional<emu::VideoView::Area> crop)
    : session_(factory, emu::SettingsValues::from_json(factory.sync_schema(), movie.sync_settings), settings,
               std::move(options)),
      dumper_(std::move(dumper)), crop_(crop), input_(session_.make_input()), length_(movie.frames.size()) {
  session_.start_playback(std::move(movie), resolver);
}

bool MovieVideo::run(std::chrono::nanoseconds time) {
  const auto until = std::chrono::steady_clock::now() + time;
  while (frames_ < length_) {
    session_.run_frame(input_); // (the movie supplies the input)
    const auto video = session_.core().video();
    dumper_->add(crop_ ? crop_view(video, *crop_) : video, session_.core().audio(), session_.core().refresh_rate(),
                 session_.core().counters().frame);
    ++frames_;
    if (std::chrono::steady_clock::now() >= until) {
      break;
    }
  }
  if (frames_ < length_) {
    return false;
  }
  if (!std::exchange(finished_, true)) {
    dumper_->finish();
  }
  return true;
}

} // namespace vitrine::host
