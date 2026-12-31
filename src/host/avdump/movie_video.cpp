// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/avdump/movie_video.h"

#include <algorithm>
#include <utility>

namespace vitrine::host {

MovieVideo::MovieVideo(const emu::CoreFactory& factory, const emu::SettingsValues& settings, SessionOptions options,
                       Movie movie, const MediaResolver& resolver, std::unique_ptr<AvDumper> dumper,
                       std::optional<RecordingCrop> crop, Film film)
    : session_(factory, emu::SettingsValues::from_json(factory.sync_schema(), movie.sync_settings), settings,
               std::move(options)),
      dumper_(std::move(dumper)), crop_(crop), film_(std::move(film)), input_(session_.make_input()),
      length_(movie.frames.size()) {
  session_.start_playback(std::move(movie), resolver);
}

void MovieVideo::set_range(std::uint64_t from, std::uint64_t to) {
  if (to != 0) {
    length_ = std::min(length_, to);
  }
  from_ = std::min(from, length_);
}

bool MovieVideo::run(std::chrono::nanoseconds time) {
  const auto until = std::chrono::steady_clock::now() + time;
  while (frames_ < length_) {
    session_.run_frame(input_); // (the movie supplies the input)
    if (frames_ >= from_) {
      const auto whole = session_.core().video();
      const auto video = crop_ ? crop_->frame(whole) : whole;
      dumper_->add(film_ ? film_(video) : video, session_.audio(), session_.core().refresh_rate(),
                   session_.core().counters().frame);
    }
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
