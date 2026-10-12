// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/session.h"

#include "common/sha1.h"
#include "common/version.h"
#include "host/state/savestate_file.h"

#include <cstring>
#include <format>
#include <stdexcept>

namespace vitrine::host {

MediaResolver file_media_resolver(std::filesystem::path movie_dir) {
  return [movie_dir = std::move(movie_dir)](const MediaEvent& e) -> std::optional<std::vector<std::uint8_t>> {
    for (const auto& candidate : {std::filesystem::path(e.path), movie_dir / e.name}) {
      std::error_code ec;
      if (!candidate.empty() && std::filesystem::exists(candidate, ec)) {
        const auto data = read_file(candidate);
        std::vector<std::uint8_t> image(data.size());
        std::memcpy(image.data(), data.data(), data.size());
        return image;
      }
    }
    return std::nullopt;
  };
}

namespace {

constexpr std::uint16_t kSessionStateVersion = 1;

} // namespace

Session::Session(const emu::CoreFactory& factory, emu::SettingsValues sync_settings, emu::SettingsValues settings,
                 SessionOptions options)
    : factory_(&factory), sync_settings_(std::move(sync_settings)), settings_(std::move(settings)) {
  if (&sync_settings_.schema() != &factory.sync_schema() || &settings_.schema() != &factory.settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schemas");
  }
  const emu::CoreCreateParams params{sync_settings_, settings_, options.deterministic, options.firmware, options.message};
  options_ = std::move(options);
  core_ = factory.create(params);
}

emu::FrameResult Session::run_frame(const emu::InputFrame& input, emu::RunFlags flags) {
  if (rewinder_ && !rewind_suspended_) {
    const auto frame = core_->counters().frame;
    if (rewinder_->should_capture(frame)) {
      capture_buffer_.clear();
      auto ar = emu::StateArchive::writer(capture_buffer_);
      sync_with_header(ar);
      rewinder_->capture(frame, capture_buffer_);
    }
  }
  const emu::InputFrame* in = &input;
  if (movie_) {
    const auto frame = core_->counters().frame;
    if (frame == 0 && skip_media_at_frame0_) {
      skip_media_at_frame0_ = false;
    } else {
      for (const auto& event : movie_->media_due(frame)) {
        apply_media_event(event);
      }
    }
    in = &movie_->input_for_frame(frame, input);
  }
  const auto result = core_->run_frame(*in, flags);
  last_lagged_ = result.lagged;
  if (movie_ && movie_->after_frame(core_->counters().frame)) {
    movie_ended_ = true;
  }
  return result;
}

FrameDigest Session::digest() const { return {hash_video(core_->video()), hash_audio(core_->audio()), last_lagged_}; }

void Session::put_settings(emu::SettingsValues settings) {
  if (&settings.schema() != &factory_->settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schema");
  }
  settings_ = std::move(settings);
  core_->put_settings(settings_);
}

std::vector<std::byte> Session::save_state() {
  std::vector<std::byte> out;
  auto ar = emu::StateArchive::writer(out);
  sync_with_header(ar);
  return out;
}

void Session::sync_with_header(emu::StateArchive& ar) {
  std::string core_id = factory_->info().id;
  std::string sync_json = sync_settings_.to_json();
  ar.section("session", kSessionStateVersion, [&] {
    ar.sync("core", core_id);
    ar.sync("sync_settings", sync_json);
    ar.sync("last_lagged", last_lagged_);
  });
  if (ar.is_reading()) {
    if (core_id != factory_->info().id) {
      throw emu::StateError(std::format("this state is for core '{}', not '{}'", core_id, factory_->info().id));
    }
    if (sync_json != sync_settings_.to_json()) {
      throw emu::StateError("this state was saved with different sync settings (" + sync_json + ")");
    }
  }
  core_->sync_state(ar);
}

void Session::load_state(std::span<const std::byte> state) {
  load_state_keep_rewind(state);
  if (rewinder_) {
    rewinder_->clear();
  }
}

void Session::enable_rewind(const RewindConfig& config) { rewinder_.emplace(config); }

emu::MediaBay& Session::media_bay() {
  auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr) {
    throw std::runtime_error("this machine has no media slots");
  }
  return *bay;
}

void Session::insert_media(std::size_t slot, std::vector<std::uint8_t> image, std::string name, std::string path) {
  auto& bay = media_bay();
  if (slot >= bay.slots().size()) {
    throw std::out_of_range("no such media slot");
  }
  InsertedMedia item{slot, std::move(name), std::move(path), sha1_hex(std::as_bytes(std::span(image))), {}};
  bay.insert(slot, image, item.name);
  item.image = std::move(image);
  if (movie_) {
    movie_->record_media({core_->counters().frame, MediaEvent::Action::Insert, slot, item.sha1, item.name, item.path});
  }
  std::erase_if(media_, [&](const InsertedMedia& m) { return m.slot == slot; });
  media_.push_back(std::move(item));
}

void Session::eject_media(std::size_t slot) {
  media_bay().eject(slot);
  if (movie_) {
    movie_->record_media({core_->counters().frame, MediaEvent::Action::Eject, slot, {}, {}, {}});
  }
  std::erase_if(media_, [&](const InsertedMedia& m) { return m.slot == slot; });
}

void Session::apply_media_event(const MediaEvent& event) {
  if (event.action == MediaEvent::Action::Eject) {
    media_bay().eject(event.slot);
    std::erase_if(media_, [&](const InsertedMedia& m) { return m.slot == event.slot; });
    return;
  }
  for (const auto& [sha1, image] : movie_media_) {
    if (sha1 == event.sha1) {
      media_bay().insert(event.slot, image, event.name);
      std::erase_if(media_, [&](const InsertedMedia& m) { return m.slot == event.slot; });
      media_.push_back({event.slot, event.name, event.path, event.sha1, image});
      return;
    }
  }
}

void Session::start_recording(std::string author) {
  Movie movie;
  movie.set_header("MovieVersion", std::string(Movie::kMovieVersion));
  movie.set_header("emuVersion", std::string("Vitrine ") + version::kString);
  movie.set_header("OriginalEmuVersion", std::string("Vitrine ") + version::kString);
  movie.set_header("Platform", factory_->info().system_id);
  movie.set_header("Core", "Vitrine." + factory_->info().id);
  movie.set_header("GameName", media_.empty() ? std::string("NoMedia") : media_.front().name);
  movie.set_header("Author", std::move(author));
  movie.set_rerecords(0);
  movie.sync_settings = sync_settings_.to_json();
  for (const auto& m : media_) {
    movie.media.push_back({0, MediaEvent::Action::Insert, m.slot, m.sha1, m.name, m.path});
  }
  if (core_->counters().frame != 0) {
    core_->reset_counters();
    movie.set_header("StartsFromSavestate", "True");
    movie.anchor_state = save_state();
  }
  if (rewinder_) {
    rewinder_->clear();
  }
  movie_.emplace(std::move(movie), controller(), factory_->info().system_id, MovieMode::Record);
  movie_ended_ = false;
}

void Session::start_playback(Movie movie, const MediaResolver& resolver) {
  if (movie.header("Core") != "Vitrine." + factory_->info().id) {
    throw std::runtime_error("this movie is for " + movie.header("Core") + ", not this machine");
  }
  if (movie.sync_settings != sync_settings_.to_json()) {
    throw std::runtime_error("this movie was recorded with different machine settings");
  }
  // Resolve every medium first, so playback never stops halfway for a missing tape.
  movie_media_.clear();
  for (const auto& e : movie.media) {
    if (e.action != MediaEvent::Action::Insert) {
      continue;
    }
    const auto image = resolver ? resolver(e) : std::nullopt;
    if (!image) {
      throw std::runtime_error("the movie needs \"" + e.name + "\", which could not be found");
    }
    if (sha1_hex(std::as_bytes(std::span(*image))) != e.sha1) {
      throw std::runtime_error("\"" + e.name + "\" is not the same file the movie was recorded with");
    }
    movie_media_.emplace_back(e.sha1, *image);
  }
  movie_.reset();
  skip_media_at_frame0_ = false;
  movie_.emplace(std::move(movie), controller(), factory_->info().system_id, MovieMode::Play);
  // Frame-0 media goes in before an anchor state loads (states check which media is inserted).
  if (movie_->movie().anchor_state) {
    for (const auto& event : movie_->media_due(0)) {
      apply_media_event(event);
    }
    load_state_keep_rewind(*movie_->movie().anchor_state);
    // The anchor already has them in, at their recorded positions: don't insert them again.
    skip_media_at_frame0_ = true;
  }
  if (rewinder_) {
    rewinder_->clear();
  }
  movie_ended_ = false;
}

bool Session::rewind_step() {
  if (!rewinder_) {
    return false;
  }
  const auto current = core_->counters().frame;
  if (current < 2) {
    return false;
  }
  const auto state = rewinder_->newest_before(current - 1);
  if (state.empty()) {
    return false;
  }
  load_state_keep_rewind(state);
  return true;
}

void Session::load_state_keep_rewind(std::span<const std::byte> state) {
  // A failed load can leave a core half-written (and the header check runs after last_lagged_ is
  // read), so keep a known-good copy and restore it on any failure.
  const auto backup = save_state();
  try {
    auto ar = emu::StateArchive::reader(state);
    sync_with_header(ar);
    ar.finish();
  } catch (...) {
    auto restore = emu::StateArchive::reader(backup);
    sync_with_header(restore);
    throw;
  }
}

std::string Session::dump_state_text() {
  std::string out;
  auto ar = emu::StateArchive::text(out);
  sync_with_header(ar);
  return out;
}

} // namespace vitrine::host
