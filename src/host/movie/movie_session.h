// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/movie/MovieSession.cs, bk2/Bk2Movie*.cs (behaviour)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/controller.h"
#include "host/movie/input_log.h"
#include "host/movie/movie.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::host {

enum class MovieMode { Inactive, Play, Record, Finished };
enum class MovieEndAction { Pause, Stop, Record, Finish };

// BizHawk's movie session state machine (plan §8.3), for recording and replaying play sessions:
//  - the log index is the frame counter *before* the frame runs;
//  - Record writes the user's input, truncating anything after this frame (so loading a state or
//    rewinding mid-recording simply carries on from there);
//  - Play feeds the log instead of the user; at the end it becomes Finished and the end action
//    applies; running back inside the log (rewind) resumes Play;
//  - read-only state loads must be on the movie's timeline; read-write loads adopt the state's log,
//    switch to Record and count a rerecord.
class MovieSession {
public:
  MovieSession(Movie movie, const emu::ControllerDefinition& def, std::string system_id, MovieMode mode);

  [[nodiscard]] Movie& movie() { return movie_; }
  [[nodiscard]] const Movie& movie() const { return movie_; }
  [[nodiscard]] MovieMode mode() const { return mode_; }
  [[nodiscard]] bool read_only() const { return read_only_; }
  void set_read_only(bool on) { read_only_ = on; }
  MovieEndAction end_action = MovieEndAction::Pause;

  // The input to use for the frame about to run.
  const emu::InputFrame& input_for_frame(std::uint64_t frame, const emu::InputFrame& user);
  // After the frame ran (`frame` is the counter now). True if playback just reached the end.
  bool after_frame(std::uint64_t frame);

  void record_media(MediaEvent event);
  // Media changes due before `frame` runs (playback).
  [[nodiscard]] std::vector<MediaEvent> media_due(std::uint64_t frame) const;

  void count_rerecord() { movie_.set_rerecords(movie_.rerecords() + 1); }

  // ---- savestates ----
  // The lumps a savestate made now carries: "Frame N" + the whole log, and the media events.
  [[nodiscard]] std::string state_input_log(std::uint64_t frame) const;
  // Read-only loads only: throws std::runtime_error if the state is not on this movie's timeline.
  void check_timeline(std::uint64_t state_frame, const std::vector<std::string>& state_frames) const;
  void on_state_loaded(std::uint64_t state_frame, std::vector<std::string> state_frames,
                       std::vector<MediaEvent> state_media);

private:
  Movie movie_;
  InputLogCodec codec_;
  MovieMode mode_;
  bool read_only_;
  emu::InputFrame playback_;
};

} // namespace vitrine::host
