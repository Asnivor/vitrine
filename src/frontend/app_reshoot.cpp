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
#include "host/core_settings.h"
#include "host/movie/chapters.h"
#include "host/movie/movie.h"
#include "host/state/codec.h"
#include "host/video/film_look.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

constexpr int kFirstPreviewSeconds = 30;
constexpr int kThumbWidth = 320;
constexpr const char* kOwnLook = "own";
constexpr const char* kOwnLookConfig = "reshoot/look";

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
    std::string id, name, description;
    host::FilmLook look;
    std::filesystem::path thumb;
    bool chosen = false;
    bool fresh = false; // its picture is of the preview's present frame
  };
  struct Job {
    std::string name;
    std::filesystem::path movie, output;
    // As they were when the button was pressed.
    host::FilmLook look;
    emu::SettingsValues settings, dump;
    std::uint64_t from = 0, to = 0; // frames (`to` 0: to the end)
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
  std::uint64_t from = 0, to = 0; // the stretch for the videos (`to` 0: to the end)
  Rational exact_rate{50, 1};
  std::vector<host::Chapter> chapters;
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
      reshoot_->looks.push_back({.id = std::string(preset.id),
                                 .name = std::string(preset.name),
                                 .description = std::string(preset.description),
                                 .look = preset.look,
                                 .chosen = preset.id == "monitor"});
    }
    reshoot_->looks.push_back(
        {.id = kOwnLook,
         .name = "Your own",
         .description = "As you set it up in the next tab",
         .look = host::film_look(config_.get_settings(kOwnLookConfig, host::film_schema(), nullptr))});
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
    r.chapters = movie.chapters;
    r.from = r.to = 0;
    r.note.clear();
    restart_reshoot_preview();
    r.target = std::min<std::uint64_t>(static_cast<std::uint64_t>(kFirstPreviewSeconds * r.rate), r.length);
    show_reshoot_settings();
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
  options.firmware = firmware().provider(*r.factory);
  r.preview = std::make_unique<host::Session>(*r.factory, *r.sync, *r.settings, std::move(options));
  r.preview->start_playback(host::Movie::load(r.path), host::file_media_resolver(r.path.parent_path()));
  r.input = r.preview->make_input();
  r.frame = 0;
  const auto rate = r.preview->core().refresh_rate();
  r.exact_rate = rate;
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
  go_reshoot_preview(static_cast<std::uint64_t>(std::max<std::int64_t>(static_cast<std::int64_t>(r.target) + step, 1)));
}

void App::go_reshoot_preview(std::uint64_t frame) {
  auto& r = *reshoot_;
  if (!r.preview) {
    return;
  }
  r.target = std::clamp<std::uint64_t>(frame, 1, std::max<std::uint64_t>(r.length, 1));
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
std::filesystem::path App::reshoot_picture(host::FilmLook look, int width) {
  auto& r = *reshoot_;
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
      const auto name = std::string(stem.begin(), stem.end()) + " - " + look.id;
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
      r.jobs.push_back({.name = name,
                        .movie = r.path,
                        .output = file(n),
                        .look = look.look,
                        .settings = *r.settings,
                        .dump = dump_settings_,
                        .from = r.from,
                        .to = r.to});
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
  const auto& settings = job.settings;
  auto dump = host::dump_settings(job.dump);
  host::MovieVideo::Film film;
  std::optional<host::RecordingCrop> crop;
  if (!job.look.filmed && dump.crop) {
    crop.emplace();
  }
  if (job.look.filmed) {
    dump.resize_width = dump.resize_height = 0; // the look has its size
    film = [this, look = job.look, monitor = frontend::machine_monitor(factory.info().id, sync, settings),
            screen = machine_screen(factory, sync)](const emu::VideoView& v) {
      auto& picture = filmed_picture();
      picture.set_look(look, monitor, screen); // (nothing, unless a preview was drawn in between)
      return picture.film(v);
    };
  }
  const auto frames = (job.to != 0 ? job.to : movie.frames.size()) - job.from;
  auto chapters = host::video_chapters(movie.chapters, job.from, job.from + frames, r.exact_rate);
  host::save_chapter_list(job.output, chapters);
  const host::DumpMovie details{movie.header("GameName"), movie.header("Author"),
                                static_cast<std::uint64_t>(static_cast<double>(frames) * 1000 / std::max(r.rate, 1.0)),
                                movie.rerecords(), std::move(chapters)};
  auto dumper = std::make_unique<host::AvDumper>(host::make_dump_writer(dump, job.output, ffmpeg_path(), details),
                                                 dump.dumper_options());
  host::SessionOptions options;
  options.firmware = firmware().provider(factory);
  r.video = std::make_unique<host::MovieVideo>(factory, settings, std::move(options), std::move(movie),
                                               host::file_media_resolver(job.movie.parent_path()), std::move(dumper),
                                               crop, std::move(film));
  r.video->set_range(job.from, job.to);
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
        r.large = reshoot_picture(r.looks[r.shown].look, 0);
        r.large_fresh = r.dirty = true;
      } else if (const auto it = std::ranges::find(r.looks, false, &Reshoot::Look::fresh); it != r.looks.end()) {
        it->thumb = reshoot_picture(it->look, kThumbWidth);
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
    view.whole = r.from == 0 && r.to == 0;
    view.range = view.whole ? "The whole movie"
                            : clock(static_cast<double>(r.from) / r.rate) + " to " +
                                  clock(static_cast<double>(r.to != 0 ? r.to : r.length) / r.rate);
    for (const auto& chapter : r.chapters) {
      view.chapters.push_back({clock(static_cast<double>(chapter.frame) / r.rate), chapter.title});
    }
    const auto& large = r.looks[r.shown].look;
    view.tall = large.filmed && large.height > large.width;
    for (std::size_t i = 0; i < r.looks.size(); ++i) {
      const auto& look = r.looks[i];
      view.looks.push_back(
          {look.name, look.description,
           look.look.filmed ? std::format("{} x {}", look.look.width, look.look.height) : "The machine's own size",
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

// The tabs of settings beside the looks.
void App::show_reshoot_settings() {
  auto& r = *reshoot_;
  std::vector<ReshootTool::Page> pages;
  const auto& own = r.looks.back().look;
  ReshootTool::Page look{"look", "Your own", "", host::film_values(own)};
  for (const auto& preset : host::film_presets()) {
    look.presets.push_back({std::string(preset.id), std::string(preset.name)});
    if (preset.look == own) {
      look.preset = preset.id;
    }
  }
  pages.push_back(std::move(look));
  if (!r.settings->schema().fields().empty()) {
    const auto* model = host::model_field(*r.factory);
    pages.push_back(
        {.id = "machine",
         .title = "Machine",
         .note = "The machine's picture and sound, for all of these videos. Your own machine stays as it is.",
         .values = *r.settings,
         .model = model != nullptr ? r.sync->get_string(model->key) : std::string()});
  }
  ReshootTool::Page file{.id = "file",
                         .title = "File",
                         .note =
                             "The kind of video file, the same as in Settings > Recording. Resizing and cropping here "
                             "are for videos of the machine's own size: the others have theirs in Your own.",
                         .values = dump_settings_};
  for (const auto& field : host::dump_schema().fields()) {
    if (field.key != "capture_osd") { // (the window's)
      file.fields.push_back(field.key);
    }
  }
  pages.push_back(std::move(file));
  ui_->reshoot_tool().set_pages(std::move(pages));
}

void App::set_reshoot_look(const host::FilmLook& look) {
  auto& r = *reshoot_;
  auto& own = r.looks.back();
  own.look = look;
  own.fresh = false;
  own.chosen = true;
  r.shown = r.looks.size() - 1;
  r.large_fresh = false;
  r.dirty = true;
  config_.set_settings(kOwnLookConfig, host::film_values(look));
}

void App::change_reshoot(const std::string& page, const emu::SettingsValues& values) {
  auto& r = *reshoot_;
  if (page == "look") {
    set_reshoot_look(host::film_look(values));
  } else if (page == "file") {
    dump_settings_ = values;
  } else if (page == "machine" && r.settings) {
    *r.settings = values;
    if (r.preview) {
      r.preview->put_settings(values);
      if (r.frame < r.length && r.frame == r.target) { // most show from the next frame
        r.target = r.frame + 1;
      }
    }
    for (auto& look : r.looks) {
      look.fresh = false;
    }
    r.large_fresh = false;
    r.dirty = true;
  }
}

// The chapters are the movie's: a change is saved in its file at once.
void App::change_chapters(const std::function<void(std::vector<host::Chapter>&)>& change) {
  auto& r = *reshoot_;
  if (r.path.empty()) {
    return;
  }
  r.dirty = true;
  try {
    auto movie = host::Movie::load(r.path);
    change(movie.chapters);
    movie.save(r.path);
    r.chapters = std::move(movie.chapters);
    r.note.clear();
  } catch (const std::exception& e) {
    r.note = std::string("Could not save the chapters: ") + e.what();
  }
}

void App::mark_reshoot(int end) {
  auto& r = *reshoot_;
  if (end == 2) {
    r.from = r.to = 0;
  } else if (end == 0) {
    r.from = std::min(r.target, r.length - std::min<std::uint64_t>(r.length, 1));
    if (r.to != 0 && r.to <= r.from) {
      r.to = 0;
    }
  } else {
    r.to = r.target < r.length ? std::max<std::uint64_t>(r.target, 1) : 0;
    if (r.to != 0 && r.from >= r.to) {
      r.from = 0;
    }
  }
  r.dirty = true;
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
      .changed = [this](const std::string& page, const emu::SettingsValues& values) { change_reshoot(page, values); },
      .start_from =
          [this](const std::string&, const std::string& preset) {
            if (const auto* from = host::find_film_preset(preset)) {
              set_reshoot_look(from->look);
              show_reshoot_settings();
            }
          },
      .mark = [this](int end) { mark_reshoot(end); },
      .add_chapter =
          [this] {
            change_chapters([this](auto& chapters) {
              host::add_chapter(chapters, std::min(reshoot_->target, reshoot_->length - 1));
            });
          },
      .name_chapter =
          [this](std::size_t i, const std::string& title) {
            if (i < reshoot_->chapters.size() && reshoot_->chapters[i].title != title) {
              change_chapters([&](auto& chapters) {
                if (i < chapters.size()) {
                  host::add_chapter(chapters, chapters[i].frame, title);
                }
              });
            }
          },
      .remove_chapter =
          [this](std::size_t i) {
            change_chapters([&](auto& chapters) {
              if (i < chapters.size()) {
                chapters.erase(chapters.begin() + static_cast<std::ptrdiff_t>(i));
              }
            });
          },
      .show_chapter =
          [this](std::size_t i) {
            if (i < reshoot_->chapters.size()) {
              go_reshoot_preview(reshoot_->chapters[i].frame);
            }
          },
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
