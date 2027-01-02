// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/movie/MovieSession.cs, bk2/Bk2Movie*.cs (behaviour)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/movie/movie_session.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::host {

namespace {

InputLogCodec make_codec(const Movie& movie, const emu::ControllerDefinition& def, const std::string& system_id) {
  // Playing an existing movie: its LogKey decides the columns. A new recording uses the core's.
  return movie.log_key.empty() ? InputLogCodec(def, system_id) : InputLogCodec(def, system_id, movie.log_key);
}

} // namespace

MovieSession::MovieSession(Movie movie, const emu::ControllerDefinition& def, std::string system_id, MovieMode mode)
    : movie_(std::move(movie)),
      codec_(make_codec(movie_, def, system_id)),
      mode_(mode),
      read_only_(mode != MovieMode::Record),
      playback_(def) {
  movie_.log_key = codec_.log_key();
}

const emu::InputFrame& MovieSession::input_for_frame(std::uint64_t frame, const emu::InputFrame& user) {
  if (mode_ == MovieMode::Finished && frame < movie_.frames.size()) {
    mode_ = MovieMode::Play;  // rewound or loaded back inside the movie
  }
  switch (mode_) {
  case MovieMode::Play:
    if (frame < movie_.frames.size()) {
      codec_.decode(movie_.frames[static_cast<std::size_t>(frame)], playback_);
      return playback_;
    }
    mode_ = MovieMode::Finished;
    return user;
  case MovieMode::Record:
    if (movie_.frames.size() > frame) {
      movie_.frames.resize(static_cast<std::size_t>(frame));  // carrying on from an earlier point
      std::erase_if(movie_.media, [&](const MediaEvent& e) { return e.frame > frame; });
      std::erase_if(movie_.chapters, [&](const Chapter& c) { return c.frame > frame; });
    }
    if (movie_.frames.size() < frame) {  // never expected; keeps the index = frame invariant
      emu::InputFrame neutral = playback_;
      neutral.clear();
      while (movie_.frames.size() < frame) {
        movie_.frames.push_back(codec_.encode(neutral));
      }
    }
    movie_.frames.push_back(codec_.encode(user));
    return user;
  case MovieMode::Inactive:
  case MovieMode::Finished: return user;
  }
  return user;
}

bool MovieSession::after_frame(std::uint64_t frame) {
  if (mode_ != MovieMode::Play || frame < movie_.frames.size()) {
    return false;
  }
  switch (end_action) {
  case MovieEndAction::Record:
    mode_ = MovieMode::Record;
    read_only_ = false;
    break;
  case MovieEndAction::Stop: mode_ = MovieMode::Inactive; break;
  case MovieEndAction::Pause:
  case MovieEndAction::Finish: mode_ = MovieMode::Finished; break;
  }
  return true;
}

void MovieSession::record_media(MediaEvent event) {
  if (mode_ == MovieMode::Record) {
    movie_.media.push_back(std::move(event));
  }
}

std::vector<MediaEvent> MovieSession::media_due(std::uint64_t frame) const {
  std::vector<MediaEvent> due;
  if (mode_ == MovieMode::Play) {
    for (const auto& e : movie_.media) {
      if (e.frame == frame) {
        due.push_back(e);
      }
    }
  }
  return due;
}

std::string MovieSession::state_input_log(std::uint64_t frame) const {
  return "Frame " + std::to_string(frame) + "\n" + movie_.input_log_text();
}

void MovieSession::check_timeline(std::uint64_t state_frame, const std::vector<std::string>& state_frames) const {
  if (state_frame > movie_.frames.size() && mode_ != MovieMode::Finished) {
    throw std::runtime_error("this savestate is from after the end of the movie");
  }
  const auto n = std::min<std::uint64_t>(state_frame, movie_.frames.size());
  if (state_frames.size() < n) {
    throw std::runtime_error("this savestate's input log is shorter than its frame number");
  }
  for (std::uint64_t i = 0; i < n; ++i) {
    if (state_frames[static_cast<std::size_t>(i)] != movie_.frames[static_cast<std::size_t>(i)]) {
      throw std::runtime_error("this savestate is from a different timeline (input differs at frame " +
                               std::to_string(i) + ")");
    }
  }
}

void MovieSession::on_state_loaded(std::uint64_t state_frame, std::vector<std::string> state_frames,
                                   std::vector<MediaEvent> state_media) {
  if (read_only_) {
    mode_ = state_frame < movie_.frames.size() ? MovieMode::Play : MovieMode::Finished;
    return;
  }
  // Read-write: the state's log becomes the movie, cut at the state's frame; recording continues.
  if (state_frames.size() > state_frame) {
    state_frames.resize(static_cast<std::size_t>(state_frame));
  }
  movie_.frames = std::move(state_frames);
  std::erase_if(state_media, [&](const MediaEvent& e) { return e.frame > state_frame; });
  std::erase_if(movie_.chapters, [&](const Chapter& c) { return c.frame > state_frame; });
  movie_.media = std::move(state_media);
  mode_ = MovieMode::Record;
  count_rerecord();
}

} // namespace vitrine::host
