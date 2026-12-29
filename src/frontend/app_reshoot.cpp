// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Re-shoot in the GUI (docs/re-shoot.md): a movie's looks previewed on one of its own frames, and the videos made one
// after another on machines of their own, a slice each loop.

#include "cores/registry.h"
#include "frontend/app.h"
#include "window/file_dialogs.h"
#include "frontend/filmed_picture.h"
#include "frontend/monitors.h"
#include "host/avdump/dump_settings.h"
#include "host/avdump/movie_video.h"
#include "host/movie/movie.h"
#include "host/state/codec.h"
#include "host/video/film_look.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

constexpr int kFirstPreviewSeconds = 30;
constexpr int kThumbWidth = 320;

std::string clock(double seconds) {
  const auto s = static_cast<int>(seconds);
  return s >= 3600 ? std::format("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60)
                   : std::format("{}:{:02}", s / 60, s % 60);
}

const emu::CoreFactory& movie_machine(const host::Movie& movie) {
  const std::string core = movie.header("Core");
  const auto* factory = cores::find_core(core.starts_with("Vitrine.") ? core.substr(8) : core);
  if (factory == nullptr) {
    throw std::runtime_error("this movie is for a machine Vitrine doesn't have (" + core + ")");
  }
  return *factory;
}

} // namespace

struct App::Reshoot {
  struct Look {
    const host::FilmPreset* preset = nullptr;
    std::filesystem::path thumb;
    bool chosen = false;
    bool fresh = false; // its picture is of the preview's present frame
  };
  struct Job {
    std::string name;
    const host::FilmPreset* preset = nullptr;
    std::filesystem::path movie, output;
    std::string state = "Waiting";
    int percent = 0;
    bool over = false;
  };

  std::filesystem::path path;
  const emu::CoreFactory* factory = nullptr;
  std::unique_ptr<emu::SettingsValues> settings, sync;
  std::uint64_t length = 0; // frames
  double rate = 50;
  std::unique_ptr<host::Session> preview;
  emu::InputFrame input;
  std::uint64_t frame = 0, target = 0;
  std::vector<Look> looks;
  std::size_t shown = 1;
  std::filesystem::path large;
  bool large_fresh = false;
  std::string note;
  int pictures = 0;
  std::vector<std::filesystem::path> files; // pictures made, to be removed

  std::vector<Job> jobs;
  std::unique_ptr<host::MovieVideo> video; // the job being made
  std::size_t making = 0;
  std::filesystem::path folder;
  bool dirty = true;
};

FilmedPicture& App::filmed_picture() {
  if (!filmed_picture_) {
    filmed_picture_ = std::make_unique<FilmedPicture>(device_, find_ui_dir(), true);
  }
  return *filmed_picture_;
}

void App::open_reshoot(const std::filesystem::path& movie) {
  if (!reshoot_) {
    reshoot_ = std::make_shared<Reshoot>();
    for (const auto& preset : host::film_presets()) {
      reshoot_->looks.push_back({.preset = &preset, .chosen = preset.id == "monitor"});
    }
  }
  if (state_ == State::Running) {
    set_state(State::Menu);
  }
  reshoot_->dirty = true;
  ui_->reshoot_tool().open();
  if (!movie.empty()) {
    load_reshoot(movie);
  } else if (reshoot_->path.empty()) {
    choose_reshoot_movie();
  }
}

void App::choose_reshoot_movie() {
  dialogs_->open({{"Vitrine movie", "vtm"}}, data_dir("paths/movies", "movies"),
                 [this](const std::filesystem::path& p) { load_reshoot(p); });
}

void App::load_reshoot(const std::filesystem::path& path) {
  auto& r = *reshoot_;
  r.dirty = true;
  try {
    const auto movie = host::Movie::load(path);
    const auto& factory = movie_machine(movie);
    r.factory = &factory;
    r.path = path;
    r.sync = std::make_unique<emu::SettingsValues>(
        emu::SettingsValues::from_json(factory.sync_schema(), movie.sync_settings));
    r.settings = std::make_unique<emu::SettingsValues>(
        config_.get_settings("cores/" + factory.info().id + "/settings", factory.settings_schema(), nullptr));
    r.length = movie.frames.size();
    r.note.clear();
    restart_reshoot_preview();
    r.target = std::min<std::uint64_t>(static_cast<std::uint64_t>(kFirstPreviewSeconds * r.rate), r.length);
  } catch (const std::exception& e) {
    r.path.clear();
    r.preview.reset();
    r.note = std::string("Could not open the movie: ") + e.what();
  }
}

// The preview's machine, from the start of the movie.
void App::restart_reshoot_preview() {
  auto& r = *reshoot_;
  host::SessionOptions options;
  options.firmware = firmware().provider(r.factory->firmware());
  r.preview = std::make_unique<host::Session>(*r.factory, *r.sync, *r.settings, std::move(options));
  r.preview->start_playback(host::Movie::load(r.path), host::file_media_resolver(r.path.parent_path()));
  r.input = r.preview->make_input();
  r.frame = 0;
  const auto rate = r.preview->core().refresh_rate();
  r.rate = static_cast<double>(rate.num) / static_cast<double>(rate.den);
  for (auto& look : r.looks) {
    look.fresh = false;
  }
  r.large_fresh = false;
}

void App::move_reshoot_preview(int seconds) {
  auto& r = *reshoot_;
  if (!r.preview) {
    return;
  }
  const auto step = static_cast<std::int64_t>(seconds * r.rate);
  const auto to =
      std::clamp<std::int64_t>(static_cast<std::int64_t>(r.target) + step, 1, static_cast<std::int64_t>(r.length));
  r.target = static_cast<std::uint64_t>(to);
  r.dirty = true;
  try {
    if (r.target < r.frame) {
      restart_reshoot_preview();
    }
  } catch (const std::exception& e) {
    r.note = e.what();
    r.preview.reset();
  }
}

// The preview's frame in a look, as a PNG in the cache. `width` 0: at the look's own size.
std::filesystem::path App::reshoot_picture(const host::FilmPreset& preset, int width) {
  auto& r = *reshoot_;
  auto look = preset.look;
  auto view = r.preview->core().video();
  if (look.filmed) {
    if (width > 0) {
      look.height = (look.height * width / look.width) & ~1;
      look.width = width;
    }
    auto& film = filmed_picture();
    film.set_look(look,
                  frontend::machine_monitor(r.factory->info().id, r.preview->sync_settings(), r.preview->settings()),
                  machine_screen(*r.factory, r.preview->sync_settings()));
    view = film.film(view);
  }
  const auto png = host::encode_png(view);
  const auto dir = data_dir("paths/cache", "cache");
  std::filesystem::create_directories(dir);
  auto path = dir / std::format("reshoot-{}.png", ++r.pictures);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  r.files.push_back(path);
  return path;
}

void App::make_reshoot_videos() {
  auto& r = *reshoot_;
  const auto settings = host::dump_settings(dump_settings_);
  r.dirty = true;
  if (settings.writer == "ffmpeg" && ffmpeg_path().empty()) {
    r.note = "Making videos needs ffmpeg: Video > Get ffmpeg downloads it";
    return;
  }
  try {
    const auto extension = host::dump_extension(settings);
    r.folder = data_dir("paths/videos", "videos");
    std::filesystem::create_directories(r.folder);
    std::erase_if(r.jobs, [](const auto& j) { return j.over; });
    r.making = 0;
    for (const auto& look : r.looks) {
      if (!look.chosen) {
        continue;
      }
      const auto stem = r.path.stem().u8string();
      const auto name = std::string(stem.begin(), stem.end()) + " - " + std::string(look.preset->id);
      const auto taken = [&](const std::filesystem::path& p) {
        return std::filesystem::exists(p) || std::ranges::any_of(r.jobs, [&](const auto& j) { return j.output == p; });
      };
      const auto file = [&](int n) {
        const auto s = name + (n > 1 ? std::format(" ({})", n) : "") + (extension.empty() ? "" : "." + extension);
        return r.folder / std::filesystem::path(std::u8string(s.begin(), s.end()));
      };
      int n = 1;
      while (taken(file(n))) {
        ++n;
      }
      r.jobs.push_back({.name = name, .preset = look.preset, .movie = r.path, .output = file(n)});
    }
    r.note.clear();
  } catch (const std::exception& e) {
    r.note = std::string("Could not make the videos: ") + e.what();
  }
}

void App::start_reshoot_job(std::size_t index) {
  auto& r = *reshoot_;
  auto& job = r.jobs[index];
  auto movie = host::Movie::load(job.movie);
  const auto& factory = movie_machine(movie);
  const auto sync = emu::SettingsValues::from_json(factory.sync_schema(), movie.sync_settings);
  const auto settings =
      config_.get_settings("cores/" + factory.info().id + "/settings", factory.settings_schema(), nullptr);
  auto dump = host::dump_settings(dump_settings_);
  host::MovieVideo::Film film;
  if (job.preset->look.filmed) {
    dump.resize_width = dump.resize_height = 0; // the look has its size
    film = [this, look = job.preset->look, monitor = frontend::machine_monitor(factory.info().id, sync, settings),
            screen = machine_screen(factory, sync)](const emu::VideoView& v) {
      auto& picture = filmed_picture();
      picture.set_look(look, monitor, screen); // (nothing, unless a preview was drawn in between)
      return picture.film(v);
    };
  }
  const host::DumpMovie details{
      movie.header("GameName"), movie.header("Author"),
      static_cast<std::uint64_t>(static_cast<double>(movie.frames.size()) * 1000 / std::max(r.rate, 1.0)),
      movie.rerecords()};
  auto dumper = std::make_unique<host::AvDumper>(host::make_dump_writer(dump, job.output, ffmpeg_path(), details),
                                                 dump.dumper_options());
  host::SessionOptions options;
  options.firmware = firmware().provider(factory.firmware());
  r.video = std::make_unique<host::MovieVideo>(factory, settings, std::move(options), std::move(movie),
                                               host::file_media_resolver(job.movie.parent_path()), std::move(dumper),
                                               std::nullopt, std::move(film));
  r.making = index;
}

void App::cancel_reshoot() {
  auto& r = *reshoot_;
  r.video.reset();
  for (auto& job : r.jobs) {
    if (!job.over) {
      job.over = true;
      job.state = job.percent > 0 ? "Stopped: the video is unfinished" : "Stopped";
    }
  }
  r.dirty = true;
}

// Each loop: the preview nearer its frame, then its pictures, one at a time; and a slice of the video being made.
void App::update_reshoot() {
  if (!reshoot_) {
    return;
  }
  auto& r = *reshoot_;
  using namespace std::chrono_literals;
  const bool open = ui_->reshoot_tool().is_open();
  if (open && r.preview) {
    try {
      const auto until = std::chrono::steady_clock::now() + 12ms;
      if (r.frame < r.target) {
        while (r.frame < r.target && std::chrono::steady_clock::now() < until) {
          r.preview->run_frame(r.input);
          ++r.frame;
        }
        for (auto& look : r.looks) {
          look.fresh = false;
        }
        r.large_fresh = false;
        r.dirty = true;
      } else if (!r.large_fresh) {
        r.large = reshoot_picture(*r.looks[r.shown].preset, 0);
        r.large_fresh = r.dirty = true;
      } else if (const auto it = std::ranges::find(r.looks, false, &Reshoot::Look::fresh); it != r.looks.end()) {
        it->thumb = reshoot_picture(*it->preset, kThumbWidth);
        it->fresh = r.dirty = true;
      } else if (r.files.size() > r.looks.size() + 1) {
        // the older pictures, no longer shown
        std::error_code ec;
        std::erase_if(r.files, [&](const auto& f) {
          if (f == r.large || std::ranges::any_of(r.looks, [&](const auto& l) { return l.thumb == f; })) {
            return false;
          }
          std::filesystem::remove(f, ec);
          return true;
        });
      }
    } catch (const std::exception& e) {
      r.preview.reset();
      r.note = std::string("The preview stopped: ") + e.what();
      r.dirty = true;
    }
  }

  const auto waiting = std::ranges::find(r.jobs, false, &Reshoot::Job::over);
  if (waiting != r.jobs.end()) {
    auto& job = *waiting;
    try {
      if (!r.video) {
        start_reshoot_job(static_cast<std::size_t>(waiting - r.jobs.begin()));
      }
      const bool done = r.video->run(state_ == State::Running ? 3ms : 25ms);
      const auto percent = static_cast<int>(r.video->frames() * 100 / std::max<std::uint64_t>(r.video->length(), 1));
      if (done) {
        r.video.reset();
        job.over = true;
        job.percent = 100;
        job.state = "Done";
        notify("Video saved: " + job.name);
        r.dirty = true;
      } else if (percent != job.percent || job.state == "Waiting") {
        job.percent = percent;
        job.state = std::format("{}%", percent);
        r.dirty = true;
      }
    } catch (const std::exception& e) {
      r.video.reset();
      job.over = true;
      job.state = e.what();
      notify("Could not make " + job.name + ": " + e.what());
      r.dirty = true;
    }
  }

  if (open && std::exchange(r.dirty, false)) {
    show_reshoot();
  }
}

void App::show_reshoot() {
  auto& r = *reshoot_;
  ReshootTool::View view;
  view.note = r.note;
  if (!r.path.empty()) {
    const auto name = r.path.stem().u8string();
    view.movie = std::string(name.begin(), name.end());
    view.details = r.factory->info().system + "  ·  " + clock(static_cast<double>(r.length) / r.rate);
    view.time = clock(static_cast<double>(r.target) / r.rate);
    view.seeking = r.frame < r.target;
    view.picture = r.large;
    const auto& large = r.looks[r.shown].preset->look;
    view.tall = large.filmed && large.height > large.width;
    for (std::size_t i = 0; i < r.looks.size(); ++i) {
      const auto& preset = *r.looks[i].preset;
      view.looks.push_back({std::string(preset.name), std::string(preset.description),
                            preset.look.filmed ? std::format("{} x {}", preset.look.width, preset.look.height)
                                               : "The machine's own size",
                            r.looks[i].thumb, r.looks[i].chosen, i == r.shown});
    }
  }
  for (const auto& job : r.jobs) {
    view.jobs.push_back({job.name, job.state, job.percent});
    view.making = view.making || !job.over;
  }
  view.can_make = !r.path.empty() && std::ranges::any_of(r.looks, &Reshoot::Look::chosen);
  ui_->reshoot_tool().set_view(view);
}

ReshootTool::Callbacks App::reshoot_callbacks() {
  return {
      .choose_movie = [this] { choose_reshoot_movie(); },
      .toggle =
          [this](std::size_t i) {
            if (i < reshoot_->looks.size()) {
              reshoot_->looks[i].chosen = !reshoot_->looks[i].chosen;
              reshoot_->dirty = true;
            }
          },
      .show =
          [this](std::size_t i) {
            if (i < reshoot_->looks.size()) {
              reshoot_->shown = i;
              reshoot_->large_fresh = false;
              reshoot_->dirty = true;
            }
          },
      .move = [this](int seconds) { move_reshoot_preview(seconds); },
      .make = [this] { make_reshoot_videos(); },
      .cancel = [this] { cancel_reshoot(); },
      .open_folder =
          [this] {
            const auto url = "file:///" + reshoot_->folder.generic_string();
            SDL_OpenURL(url.c_str());
          },
      .close =
          [this] {
            reshoot_->preview.reset(); // (the videos go on)
            reshoot_->path.clear();
            std::error_code ec;
            for (const auto& f : std::exchange(reshoot_->files, {})) {
              std::filesystem::remove(f, ec);
            }
            reshoot_->large.clear();
            for (auto& look : reshoot_->looks) {
              look.thumb.clear();
            }
          },
  };
}

} // namespace vitrine::frontend
