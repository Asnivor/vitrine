// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The session's timeline in the GUI (docs/session-timeline.md): the strip while paused, going to a moment, saving a
// stretch as a movie or a video, and the session itself kept as a movie when the machine stops.

#include "frontend/app.h"
#include "frontend/file_dialogs.h"
#include "host/avdump/dump_settings.h"
#include "host/avdump/movie_video.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

// A session shorter than this isn't worth keeping.
constexpr double kShortestSession = 20.0;
constexpr std::size_t kSessionsKept = 20;

std::string time_stamp() {
  return std::format("{:%Y%m%d-%H%M%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

// The media as the session holds them: a tape made here has no file to be found in.
host::MediaResolver media_from_memory(std::vector<host::InsertedMedia> media) {
  return [media = std::move(media)](const host::MediaEvent& event) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = std::ranges::find(media, event.sha1, &host::InsertedMedia::sha1);
    return it == media.end() ? std::nullopt : std::optional(it->image);
  };
}

} // namespace

std::string App::movie_author() const {
  const char* user = SDL_getenv("USERNAME") != nullptr ? SDL_getenv("USERNAME") : SDL_getenv("USER");
  return config_.get_string("movie/author", user != nullptr ? user : "");
}

void App::start_timeline() {
  ui_->timeline_strip().reset();
  if (session_ && host_settings_.get_bool("timeline")) {
    host::TimelineConfig config;
    config.state_bytes = static_cast<std::size_t>(host_settings_.get_int("timeline_mb")) * 1024 * 1024;
    session_->enable_timeline(config);
  }
}

// In front of the paused picture, unless a movie is recording or playing: a movie has its own course.
void App::update_timeline() {
  auto& strip = ui_->timeline_strip();
  const auto* timeline = session_ ? session_->timeline() : nullptr;
  if (timeline == nullptr || state_ != State::Menu || session_->movie() != nullptr ||
      !host_settings_.get_bool("timeline_strip")) {
    strip.hide();
    return;
  }
  strip.show(*timeline, session_->core().refresh_rate());
}

void App::toggle_timeline() {
  if (!session_) {
    return;
  }
  if (session_->timeline() == nullptr) {
    notify("Settings > Vitrine > Session timeline is off, or was when this machine started");
    return;
  }
  if (session_->movie() != nullptr) {
    notify("The timeline waits while a movie records or plays");
    return;
  }
  host_settings_.set("timeline_strip", !host_settings_.get_bool("timeline_strip"));
  save_config();
}

void App::go_to(host::Timeline::Position position) {
  if (!session_ || session_->timeline() == nullptr || session_->timeline()->now() == position) {
    return;
  }
  try {
    session_->go_to(position);
    frame_ready_ = true;
  } catch (const std::exception& e) {
    notify(std::string("Could not go there: ") + e.what());
  }
  audio_->silence();
  time_debt_ = 0;
}

void App::save_timeline_movie(std::optional<host::Timeline::Position> from, host::Timeline::Position to) {
  if (!session_) {
    return;
  }
  const auto start = data_dir("paths/movies", "movies") / (session_->factory().info().id + "-" + time_stamp() + ".vtm");
  // made now: by the time a file is chosen the machine may be another
  std::shared_ptr<host::Movie> movie;
  try {
    movie = std::make_shared<host::Movie>(session_->timeline_movie(to, from, movie_author()));
  } catch (const std::exception& e) {
    notify(std::string("Could not make the movie: ") + e.what());
    return;
  }
  dialogs_->save({{"Vitrine movie", "vtm"}}, start, [this, movie](std::filesystem::path path) {
    if (path.extension() != host::Movie::kExtension) {
      path += host::Movie::kExtension;
    }
    try {
      movie->save(path);
      notify(std::format("Movie saved: {} ({} frames)", path.filename().string(), movie->frames.size()));
    } catch (const std::exception& e) {
      notify(std::string("Could not save the movie: ") + e.what());
    }
  });
}

void App::save_timeline_video(std::optional<host::Timeline::Position> from, host::Timeline::Position to) {
  if (!session_) {
    return;
  }
  if (movie_video_) {
    notify("A video is still being made");
    return;
  }
  auto movie = std::make_shared<host::Movie>();
  try {
    *movie = session_->timeline_movie(to, from, movie_author());
  } catch (const std::exception& e) {
    notify(std::string("Could not make the video: ") + e.what());
    return;
  }
  for (auto& event : movie->media) {
    if (!event.sha1.starts_with(host::kSampledMediaPrefix)) {
      event.path.clear(); // from the session's memory, already as they went in
    }
  }
  const auto media = std::make_shared<std::vector<host::InsertedMedia>>(session_->media());
  const auto* factory = &session_->factory();
  const auto settings = session_->settings();
  const auto crop = crop_.current();
  const auto rate = session_->core().refresh_rate();
  choose_video_file([this, movie, media, factory, settings, crop, rate](std::filesystem::path path,
                                                                        const host::DumpSettings& dump) {
    try {
      const host::DumpMovie details{movie->header("GameName"), movie->header("Author"),
                                    static_cast<std::uint64_t>(movie->frames.size()) * 1000 * rate.den / rate.num, 0};
      auto dumper = std::make_unique<host::AvDumper>(host::make_dump_writer(dump, path, ffmpeg_path(), details),
                                                     dump.dumper_options());
      host::SessionOptions options;
      options.firmware = firmware().provider(factory->firmware());
      movie_video_ = std::make_unique<host::MovieVideo>(*factory, settings, std::move(options), std::move(*movie),
                                                        media_from_memory(std::move(*media)), std::move(dumper),
                                                        dump.crop ? crop : std::nullopt);
      movie_video_path_ = path;
      movie_video_said_ = 0;
      notify("Making " + path.filename().string());
    } catch (const std::exception& e) {
      movie_video_.reset();
      notify(std::string("Could not make the video: ") + e.what());
    }
  });
}

// A slice of the video being made, each loop: more of it while the user's machine is paused.
void App::update_movie_video() {
  if (!movie_video_) {
    return;
  }
  using namespace std::chrono_literals;
  try {
    const bool done = movie_video_->run(state_ == State::Running ? 3ms : 25ms);
    if (done) {
      notify(std::format("Video saved: {} ({} frames)", movie_video_path_.filename().string(), movie_video_->frames()));
      movie_video_.reset();
      return;
    }
    const auto tenth =
        static_cast<int>(movie_video_->frames() * 10 / std::max<std::uint64_t>(movie_video_->length(), 1));
    if (tenth != movie_video_said_) {
      movie_video_said_ = tenth;
      notify(std::format("Making {}: {}%", movie_video_path_.filename().string(), tenth * 10));
    }
  } catch (const std::exception& e) {
    movie_video_.reset();
    notify(std::string("Could not make the video: ") + e.what());
  }
}

// The session kept as a movie in userdata/sessions as its machine goes, so that an unplanned good run isn't lost.
void App::keep_session() {
  if (!session_ || !host_settings_.get_bool("keep_sessions") || session_->movie() != nullptr) {
    return;
  }
  const auto* timeline = session_->timeline();
  if (timeline == nullptr || timeline->empty()) {
    return;
  }
  try {
    const auto rate = session_->core().refresh_rate();
    const auto movie = session_->timeline_movie(timeline->now(), std::nullopt, movie_author());
    if (static_cast<double>(movie.frames.size()) * static_cast<double>(rate.den) <
        kShortestSession * static_cast<double>(rate.num)) {
      return;
    }
    const auto folder = data_dir("paths/sessions", "sessions");
    std::filesystem::create_directories(folder);
    movie.save(folder / (session_->factory().info().id + "-" + time_stamp() + ".vtm"));
    // only files of ours, by their names
    std::vector<std::filesystem::path> kept;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      const auto stem = entry.path().stem().string();
      const auto dash = stem.size() > 15 ? stem.size() - 16 : std::string::npos;
      if (entry.is_regular_file() && entry.path().extension() == host::Movie::kExtension && dash != std::string::npos &&
          stem[dash] == '-' && stem.find_first_not_of("0123456789-", dash) == std::string::npos) {
        kept.push_back(entry.path());
      }
    }
    std::ranges::sort(kept, {}, [](const auto& p) {
      const auto stem = p.stem().string();
      return stem.substr(stem.size() - 15);
    });
    for (std::size_t i = 0; i + kSessionsKept < kept.size(); ++i) {
      std::filesystem::remove(kept[i]);
    }
  } catch (const std::exception& e) {
    SDL_Log("Vitrine: the session was not kept: %s", e.what());
  }
}

} // namespace vitrine::frontend
