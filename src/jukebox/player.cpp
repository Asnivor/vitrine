// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/player.h"

#include "cores/registry.h"
#include "jukebox/rip/vgm_recorder.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace vitrine::jukebox {

Player::Player(const Track& track, std::vector<std::uint8_t> file, PlayerOptions options)
    : track_(track), options_(options) {
  const auto* factory = cores::find_core(track.core);
  if (factory == nullptr) {
    throw std::runtime_error("no core plays " + track.path.filename().string());
  }
  host::SessionOptions session_options;
  session_options.firmware = options_.firmware;
  session_ = std::make_unique<host::Session>(*factory, emu::SettingsValues(factory->sync_schema()),
                                             emu::SettingsValues(factory->settings_schema()), session_options);
  session_->insert_media(0, std::move(file), track.path.filename().string(), track.path.string());
  // always: a file's first track needn't be the song it starts on (an .ay's first song, a SID tune's start song)
  session_->seek_media(0, static_cast<std::size_t>(track.song));
  idle_ = session_->make_input();
  length_ = track.length_frames != 0 ? track.length_frames : options.default_length_frames;
  fade_ = track.length_frames != 0 ? track.fade_frames : options.default_fade_frames;
}

bool Player::step() {
  if (options_.stop_at_length && frame_ >= length_ + fade_) {
    ended_ = true;
  }
  if (ended_) {
    return false;
  }
  session_->run_frame(idle_);
  const auto samples = session_->core().audio().samples;
  audio_.assign(samples.begin(), samples.end());

  // the fade: the gain falls linearly from the length's frame over the fade's frames
  if (options_.stop_at_length && frame_ >= length_) {
    const std::uint32_t into = frame_ - length_;
    const std::size_t n = audio_.size() / 2;
    for (std::size_t i = 0; i < n; ++i) {
      const double t = (into + static_cast<double>(i) / static_cast<double>(n)) / fade_;
      const double gain = std::clamp(1.0 - t, 0.0, 1.0);
      audio_[2 * i] = static_cast<std::int16_t>(audio_[2 * i] * gain);
      audio_[2 * i + 1] = static_cast<std::int16_t>(audio_[2 * i + 1] * gain);
    }
  }

  int peak = 0;
  for (const auto v : samples) {
    peak = std::max(peak, std::abs(static_cast<int>(v)));
  }
  if (peak >= options_.silence_level) {
    sounded_ = true;
    quiet_run_ = 0;
  } else if (++quiet_run_ >= (sounded_ ? options_.silence_frames : 2 * options_.silence_frames)) {
    ended_ = true;
    ended_on_silence_ = true;
  }
  ++frame_;
  return true;
}

std::uint64_t render(const Track& track, std::vector<std::uint8_t> file, std::unique_ptr<host::AvWriter> writer,
                     const PlayerOptions& options) {
  Player player(track, std::move(file), options);
  host::AvDumper dumper(std::move(writer));
  std::uint64_t frames = 0;
  while (player.step()) {
    dumper.add(player.video(), emu::AudioView{player.audio()}, player.fps());
    ++frames;
  }
  dumper.finish();
  return frames;
}

std::uint64_t render(const std::vector<Track>& tracks, const std::vector<std::uint8_t>& file,
                     std::unique_ptr<host::AvWriter> writer, const PlayerOptions& options) {
  host::AvDumper dumper(std::move(writer));
  std::uint64_t frames = 0;
  for (const auto& track : tracks) {
    Player player(track, file, options);
    while (player.step()) {
      dumper.add(player.video(), emu::AudioView{player.audio()}, player.fps());
      ++frames;
    }
  }
  dumper.finish();
  return frames;
}

std::optional<std::vector<std::uint8_t>> export_vgm(const Track& track, std::vector<std::uint8_t> file,
                                                    std::string* error) {
  try {
    PlayerOptions o;
    o.stop_at_length = false;  // past its length: the loop must play twice to be found
    Player player(track, std::move(file), o);
    VgmRecorder recorder(player.session());
    const std::uint32_t limit =
        track.length_frames != 0 ? std::min<std::uint32_t>(2 * track.length_frames + 300, 50 * 60 * 15) : 50 * 60 * 6;
    while (player.frame() < limit && player.step()) {
      recorder.frame_done();
    }
    cores::vgm::Tag tag;
    tag.title = track.title;
    tag.author = track.author;
    tag.game = track.misc;
    tag.notes = "Saved by Vitrine's jukebox";
    auto rip = recorder.rip(tag);
    if (!rip) {
      if (error != nullptr) {
        *error = "nothing sounded on its chips";
      }
      return std::nullopt;
    }
    return std::move(rip->file);
  } catch (const std::exception& e) {
    if (error != nullptr) {
      *error = e.what();
    }
    return std::nullopt;
  }
}

} // namespace vitrine::jukebox
