// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/avdump/av_dump.h"
#include "host/session.h"
#include "jukebox/track.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

struct PlayerOptions {
  // For a track whose file gives no length: how long before it fades (aylet's default is 3 minutes).
  std::uint32_t default_length_frames = 50 * 180;
  std::uint32_t default_fade_frames = 50 * 10;
  // A track that falls silent for this long has ended (after sounding; or from the start, twice
  // as long).
  std::uint32_t silence_frames = 50 * 4;
  // Peak sample level below which a frame counts as silent.
  int silence_level = 64;
  // Play to the end of the file's length and fade (false: run until stopped, as a loop).
  bool stop_at_length = true;
  // The core's firmware (the C64's ROMs, for SID tunes); empty: none.
  emu::FirmwareProvider firmware;
};

// Plays one track: a Session on the track's core with the track's file in, at its song, and the
// jukebox's own part on top - the fade-out at the track's length, and the end on silence. The core's
// output is never altered: the fade is applied to a copy (docs/jukebox.md §4.1).
class Player {
public:
  // Throws std::runtime_error if the core is unknown or refuses the file.
  Player(const Track& track, std::vector<std::uint8_t> file, PlayerOptions options = {});

  // Runs one frame. False once the track has ended (nothing more to play).
  bool step();

  [[nodiscard]] std::span<const std::int16_t> audio() const { return audio_; }
  [[nodiscard]] emu::VideoView video() const { return session_->core().video(); }
  [[nodiscard]] Rational fps() const { return session_->core().refresh_rate(); }

  [[nodiscard]] std::uint32_t frame() const { return frame_; }
  // Where the fade starts and the track ends, in frames (the file's, or the defaults).
  [[nodiscard]] std::uint32_t length_frames() const { return length_; }
  [[nodiscard]] std::uint32_t fade_frames() const { return fade_; }
  [[nodiscard]] bool ended() const { return ended_; }
  [[nodiscard]] bool ended_on_silence() const { return ended_on_silence_; }

  [[nodiscard]] host::Session& session() { return *session_; }
  [[nodiscard]] const Track& track() const { return track_; }

private:
  Track track_;
  PlayerOptions options_;
  std::unique_ptr<host::Session> session_;
  emu::InputFrame idle_;
  std::vector<std::int16_t> audio_;
  std::uint32_t frame_ = 0;
  std::uint32_t length_ = 0, fade_ = 0;
  std::uint32_t quiet_run_ = 0;
  bool sounded_ = false;
  bool ended_ = false, ended_on_silence_ = false;
};

// Plays a track to its end into a writer (WAV, or FLAC through ffmpeg). Returns the frames written.
std::uint64_t render(const Track& track, std::vector<std::uint8_t> file, std::unique_ptr<host::AvWriter> writer,
                     const PlayerOptions& options = {});
// A track as a VGM log (docs/jukebox.md §7a): played and recorded through the core's SoundChipLog, then
// ripped as a machine's music is - from its first sound, once round its loop with the loop point set.
// nullopt with `error` if it can't be (a beeper tune: no chip to log) or nothing sounded.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> export_vgm(const Track& track, std::vector<std::uint8_t> file,
                                                                  std::string* error = nullptr);

// Several tracks of one file, one after another, into one writer (a playlist as one recording).
std::uint64_t render(const std::vector<Track>& tracks, const std::vector<std::uint8_t>& file,
                     std::unique_ptr<host::AvWriter> writer, const PlayerOptions& options = {});

} // namespace vitrine::jukebox
