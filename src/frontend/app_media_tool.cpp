// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The media tool (docs/media-library.md): what an image is, the files on it, converting it and making blank ones. All
// of it can be done with `vitrine-cli media` too.

#include "frontend/app.h"
#include "host/media/image_tool.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <future>
#include <random>
#include <utility>

namespace vitrine::frontend {

namespace {

constexpr std::size_t kMostRows = 1000; // the list draws no more
constexpr std::size_t kPreviewLines = 128;
constexpr std::uint64_t kPreviewBytes = 4u << 20; // a larger file isn't read just to be looked at

std::string utf8(const std::filesystem::path& path) {
  const auto u = path.u8string();
  return {u.begin(), u.end()};
}

std::string amount(std::uint64_t bytes) {
  return bytes < 10'000            ? std::format("{} bytes", bytes)
         : bytes < 10ull << 20     ? std::format("{} KB", bytes >> 10)
         : bytes < 10'240ull << 20 ? std::format("{} MB", bytes >> 20)
                                   : std::format("{} GB", bytes >> 30);
}

const char* sure(media::Certainty c) {
  switch (c) {
  case media::Certainty::Signature:
  case media::Certainty::Contents:
    return "certain";
  case media::Certainty::Size:
    return "likely";
  case media::Certainty::Name:
    return "by its name only";
  case media::Certainty::Possible:
    break;
  }
  return "possible";
}

std::string joined(std::initializer_list<std::string_view> parts) {
  std::string out;
  for (const auto p : parts) {
    if (!p.empty()) {
      out += (out.empty() ? "" : "  ·  ") + std::string(p);
    }
  }
  return out;
}

} // namespace

struct App::MediaWork {
  MediaTool::View view;
  std::shared_ptr<media::Medium> medium;
  std::filesystem::path path;
  std::size_t volume = 0;
  std::vector<media::FileEntry> folders; // those opened, the innermost last
  std::vector<media::FileEntry> files;   // what the window lists
  int selected = -1;
  std::shared_ptr<media::ImageEdit> edit; // the image being changed; null: it is as it was opened
  const media::Target* target = nullptr;
  media::Conversion conversion;
  const media::Blank* blank = nullptr;
  // saving, on a thread of its own: a hard disk holds a lot
  std::future<std::string> job; // how it went
  std::atomic<int> saved{0};
  std::atomic<bool> stop{false};

  // The image with its changes. Only while there is a `medium`.
  [[nodiscard]] const media::Medium& now() const { return edit ? edit->medium() : *medium; }
  // The open folder as a path for host::add_from_disk, and what is in it.
  [[nodiscard]] std::string folder_path() const {
    std::string joined;
    for (const auto& f : folders) {
      joined += (joined.empty() ? "" : "/") + f.name;
    }
    return joined;
  }
  [[nodiscard]] const media::FilingSystem* filing() const {
    const auto& m = now();
    return medium && volume < m.volumes.size() ? m.volumes[volume].files.get() : nullptr;
  }
};

App::MediaWork& App::media_work() {
  if (!media_work_) {
    media_work_ = std::make_shared<MediaWork>();
  }
  return *media_work_;
}

void App::open_media_tool(const std::filesystem::path& image) {
  auto& w = media_work();
  if (!image.empty() && !w.job.valid()) {
    if (w.edit && w.edit->changed()) {
      w.view.note = "This image has changes that aren't saved: save or discard them first.";
      show_media_tool();
      return;
    }
    w.view = {};
    w.edit.reset();
    w.volume = 0;
    w.path = image;
    try {
      w.medium = std::make_shared<media::Medium>(host::open_image(image));
      w.view.title = w.medium->name;
      const auto readable =
          std::ranges::find_if(w.medium->volumes, [](const media::Volume& v) { return v.files != nullptr; });
      w.volume =
          readable != w.medium->volumes.end() ? static_cast<std::size_t>(readable - w.medium->volumes.begin()) : 0;
    } catch (const std::exception& e) {
      w.medium.reset();
      w.view.note = e.what();
    }
    list_media_folder(true);
  }
  show_media_tool();
}

// The files of the open folder, or (`from_top`) of the volume.
void App::list_media_folder(bool from_top) {
  auto& w = media_work();
  if (from_top) {
    w.folders.clear();
  }
  w.files.clear();
  w.selected = -1;
  w.view.preview.clear();
  const auto* files = w.filing();
  if (files == nullptr) {
    return;
  }
  try {
    w.files = files->list(w.folders.empty() ? nullptr : &w.folders.back());
  } catch (const std::exception& e) {
    w.view.note = e.what();
  }
  if (w.files.size() > kMostRows) {
    w.view.note =
        std::format("{} files here: the first {} are shown. Saving takes them all.", w.files.size(), kMostRows);
    w.files.resize(kMostRows);
  }
}

void App::look_at_media_file(int row) {
  auto& w = media_work();
  if (row < 0 || static_cast<std::size_t>(row) >= w.files.size() || w.filing() == nullptr) {
    return;
  }
  const auto e = w.files[static_cast<std::size_t>(row)];
  w.view.note.clear();
  if (e.folder) {
    w.folders.push_back(e);
    list_media_folder(false);
    return;
  }
  w.selected = row;
  w.view.preview.clear();
  std::string problem;
  if (e.size <= kPreviewBytes) {
    try {
      const auto data = w.filing()->read(e);
      problem = data.problem.empty() && !data.bad.empty() ? "parts of it can't be read" : data.problem;
      w.view.preview = host::preview(data.bytes, kPreviewLines).lines;
    } catch (const std::exception& x) {
      problem = x.what();
    }
  } else {
    problem = "too large to show here";
  }
  w.view.selected_about = joined({amount(e.size), e.kind, e.date, e.attributes, e.comment, problem});
}

void App::show_media_tool() {
  auto& w = media_work();
  auto& v = w.view;
  v.busy = w.job.valid();
  v.volumes.clear();
  v.files.clear();
  v.folder.clear();
  v.formats.clear();
  v.blanks.clear();
  v.what.clear();
  v.facts.clear();
  v.problem.clear();
  v.can_convert = false;
  v.can_change = files_can_change();
  v.changed = w.edit && w.edit->changed();
  const auto* files = w.filing();
  if (w.medium) {
    const auto& m = w.now();
    v.problem = m.problem;
    for (const auto& fact : m.facts) {
      v.facts += (v.facts.empty() ? "" : "  ·  ") + fact.name + ": " + fact.value;
    }
    if (const auto* f = m.format()) {
      std::string on_it;
      if (files != nullptr) {
        on_it = files->name() + (files->label().empty() ? "" : " “" + files->label() + "”");
      }
      const auto free = files != nullptr ? files->free_bytes() : std::nullopt;
      v.what = joined({std::string(f->name) + " (" + sure(m.matches.front().certainty) + ")", amount(m.size), on_it,
                       free ? amount(*free) + " free" : std::string()});
      v.can_convert = f->kind == media::Kind::Disk && m.data != nullptr;
      if (files == nullptr && v.problem.empty()) {
        v.problem = "Vitrine doesn't know how the files on it are kept.";
      }
    } else if (v.problem.empty()) {
      v.problem = "Vitrine doesn't know this kind of file.";
    }
    for (std::size_t i = 0; i < m.volumes.size(); ++i) {
      const auto& part = m.volumes[i];
      v.volumes.push_back(
          {part.name.empty() ? std::format("Part {}", i + 1) : part.name, amount(part.size), i == w.volume});
    }
  }
  if (v.page == MediaTool::Page::Files) {
    for (const auto& f : w.folders) {
      v.folder += (v.folder.empty() ? "" : " / ") + f.name;
    }
    for (std::size_t i = 0; i < w.files.size(); ++i) {
      const auto& e = w.files[i];
      v.files.push_back(
          {e.name, e.folder ? "" : std::to_string(e.size), e.kind, e.folder, static_cast<int>(i) == w.selected});
    }
    v.selected = w.selected >= 0 ? w.files[static_cast<std::size_t>(w.selected)].name : "";
    v.labelled = false;
  } else if (v.page == MediaTool::Page::Convert) {
    for (const auto* t : media::targets_for(*w.medium)) {
      v.formats.push_back({std::string(t->name), std::string(t->note), t == w.target});
    }
    v.selected = w.target != nullptr ? std::string(w.target->name) : "";
    v.losses = w.conversion.losses;
    v.converted = w.target != nullptr && !w.conversion.image.empty();
  } else {
    for (const auto& b : media::blanks()) {
      v.blanks.push_back({std::string(b.name), std::string(b.note), &b == w.blank});
    }
    v.selected = w.blank != nullptr ? std::string(w.blank->name) : "";
    v.selected_about = w.blank != nullptr ? std::string(w.blank->note) : "";
    v.labelled = w.blank != nullptr && w.blank->labelled;
  }
  ui_->media_tool().show(v);
  v.name.reset();
}

void App::save_media_files(bool all) {
  const auto start = config_.get_string("paths/media_tool", "");
  dialogs_->open_folder(path_from_utf8(start.c_str()), [this, all](const std::filesystem::path& folder) {
    auto& w = media_work();
    if (w.job.valid() || w.filing() == nullptr) {
      return;
    }
    config_.set_string("paths/media_tool", utf8(folder));
    save_config();
    // one file; or what is listed, in a folder with the image's name
    std::optional<media::FileEntry> what;
    auto to = folder;
    if (!all && w.selected >= 0) {
      what = w.files[static_cast<std::size_t>(w.selected)];
    } else if (!w.folders.empty()) {
      what = w.folders.back();
      to /= path_from_utf8(media::safe_file_name(what->name).c_str());
    } else {
      to /= path_from_utf8(media::safe_file_name(utf8(w.path.stem())).c_str());
      if (w.medium->volumes.size() > 1) {
        to /= path_from_utf8(media::safe_file_name(w.medium->volumes[w.volume].name).c_str());
      }
    }
    w.saved = 0;
    w.stop = false;
    w.job = std::async(
        std::launch::async, [work = media_work_, medium = w.medium, edit = w.edit, files = w.filing(), what, to] {
          int damaged = 0;
          try {
            host::save_files(*files, what ? &*what : nullptr, to, [&](const host::SavedFile& f) {
              ++work->saved;
              damaged += f.problem.empty() ? 0 : 1;
              return !work->stop;
            });
          } catch (const std::exception& e) {
            return std::format("Stopped after {}: {}", work->saved.load(), e.what());
          }
          const int n = work->saved;
          return std::format("{} {} file{} to {}{}", work->stop ? "Stopped: saved" : "Saved", n, n == 1 ? "" : "s",
                             utf8(to), damaged == 0 ? "" : std::format(". {} of them came out damaged.", damaged));
        });
    show_media_tool();
  });
}

// Once a loop: how far the saving has got.
void App::update_media_tool() {
  if (!media_work_ || !media_work_->job.valid()) {
    return;
  }
  auto& w = *media_work_;
  if (w.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    w.view.note = w.job.get();
  } else if (SDL_GetTicks() >= media_note_due_) {
    media_note_due_ = SDL_GetTicks() + 250;
    w.view.note = std::format("Saving… {} files", w.saved.load());
  } else {
    return;
  }
  if (ui_->media_tool().is_open()) {
    show_media_tool();
  } else if (!w.job.valid()) {
    notify(w.view.note);
  }
}

void App::stop_media_tool() {
  if (media_work_ && media_work_->job.valid()) {
    media_work_->stop = true;
    media_work_->job.wait();
  }
}

// Whether files can be added to what is open and taken off it.
bool App::files_can_change() {
  auto& w = media_work();
  if (!w.medium || w.filing() == nullptr || !w.filing()->can_change() || w.medium->data == nullptr) {
    return false;
  }
  if (!w.edit) { // the format may stand in the way
    try {
      w.edit = std::make_shared<media::ImageEdit>(*w.medium);
      list_media_folder(false);
    } catch (const std::exception&) {
      return false;
    }
  }
  return true;
}

// The path of the file that is picked, or else of the open folder.
std::string App::chosen_media_path() {
  auto& w = media_work();
  auto path = w.folder_path();
  if (w.selected >= 0) {
    path += (path.empty() ? "" : "/") + w.files[static_cast<std::size_t>(w.selected)].name;
  }
  return path;
}

// Changes the image in memory and lists it again. `apply` says how it went.
void App::change_media(const std::function<std::string(media::ImageEdit&)>& apply) {
  auto& w = media_work();
  if (!files_can_change()) {
    return;
  }
  std::string note;
  try {
    note = apply(*w.edit);
  } catch (const std::exception& e) {
    note = std::string("Not done: ") + e.what() + ".";
  }
  list_media_folder(false);
  w.view.note = note;
  show_media_tool();
}

void App::media_tool_action(const std::string& action, int index) {
  auto& w = media_work();
  auto& v = w.view;
  const auto i = static_cast<std::size_t>(std::max(0, index));
  if (action == "stop") {
    w.stop = true;
    return;
  }
  if (w.job.valid()) {
    return; // the image is being read
  }
  const auto save_as = [this](std::string_view extension, std::string_view kind, const std::string& stem,
                              media::Conversion made) {
    const auto name = path_from_utf8((stem + "." + std::string(extension)).c_str());
    dialogs_->save({{std::string(kind), std::string(extension)}},
                   path_from_utf8(config_.get_string("paths/media_tool", "").c_str()) / name,
                   [this, made = std::move(made), extension](std::filesystem::path to) {
                     if (to.extension().empty()) {
                       to += "." + std::string(extension);
                     }
                     auto& work = media_work();
                     try {
                       for (const auto& file : media::output_files(made, to)) {
                         host::save_new_file(file.path, file.bytes);
                       }
                       config_.set_string("paths/media_tool", utf8(to.parent_path()));
                       save_config();
                       work.view.note = "Saved " + utf8(to);
                     } catch (const std::exception& e) {
                       work.view.note = std::string("Not saved: ") + e.what();
                     }
                     show_media_tool();
                   });
  };
  if (action == "open") {
    dialogs_->open({{"Every file", "*"}}, path_from_utf8(config_.get_string("paths/media_tool_images", "").c_str()),
                   [this](const std::filesystem::path& p) {
                     config_.set_string("paths/media_tool_images", utf8(p.parent_path()));
                     save_config();
                     open_media_tool(p);
                   });
    return;
  }
  if (action == "save_file" || action == "save_all") {
    save_media_files(action == "save_all");
    return;
  }
  if (action == "save_converted") {
    if (w.target != nullptr) {
      save_as(w.target->extension, w.target->name, utf8(w.path.stem()), w.conversion);
    }
    return;
  }
  if (action == "save_blank") {
    if (w.blank != nullptr) {
      media::BlankOptions options;
      const auto label = ui_->media_tool().label();
      options.label = w.blank->labelled ? label : "";
      options.serial = static_cast<std::uint32_t>(std::random_device{}()) & 0xFFFFFF; // no two disks alike
      const auto stem = options.label.empty() ? "blank" : media::safe_file_name(label);
      save_as(w.blank->extension, w.blank->name, stem, {.image = media::make_blank(*w.blank, options)});
    }
    return;
  }
  if (action == "save_copy") {
    if (w.edit) {
      try {
        const auto dot = w.medium->name.rfind('.');
        const auto own = dot != std::string::npos ? w.medium->name.substr(dot + 1) : std::string("img");
        save_as(own, w.medium->format()->name, utf8(w.path.stem()) + " (changed)", {.image = w.edit->image()});
      } catch (const std::exception& e) {
        v.note = std::string("Not saved: ") + e.what();
        show_media_tool();
      }
    }
    return;
  }
  if (action == "add") {
    dialogs_->open_many({{"Every file", "*"}}, path_from_utf8(config_.get_string("paths/media_tool", "").c_str()),
                        [this](const std::vector<std::filesystem::path>& files) {
                          change_media([&](auto& edit) {
                            auto& work = media_work();
                            int count = 0;
                            for (const auto& f : files) {
                              count += host::add_from_disk(edit, work.volume, work.folder_path(), f);
                            }
                            return std::format("Added {} file{}. Save the changes to keep {}.", count,
                                               count == 1 ? "" : "s", count == 1 ? "it" : "them");
                          });
                        });
    return;
  }
  v.note.clear();
  const bool picked = w.selected >= 0 || !w.folders.empty();
  if ((action == "rename" || action == "delete") && !picked) {
    v.note = "Pick a file first.";
  } else if (action == "folder" || action == "rename") {
    v.naming = action == "folder" ? "folder" : "file";
    v.name = action == "folder"  ? ""
             : w.selected >= 0   ? w.files[static_cast<std::size_t>(w.selected)].name
             : w.folders.empty() ? ""
                                 : w.folders.back().name;
  } else if (action == "no_name") {
    v.naming.clear();
  } else if (action == "name" && !v.naming.empty()) {
    const auto wanted = ui_->media_tool().label();
    const bool folder = v.naming == "folder";
    v.naming.clear();
    change_media([&](auto& edit) {
      if (folder) {
        return "Made " + edit.make_folder(w.volume, w.folder_path(), wanted) + ".";
      }
      const auto path = chosen_media_path();
      const auto name = edit.rename(w.volume, path, wanted);
      if (w.selected < 0 && !w.folders.empty()) {
        w.folders.back().name = name;
      }
      return "Its name is now " + name + ".";
    });
    return;
  } else if (action == "delete") {
    change_media([&](auto& edit) {
      const auto path = chosen_media_path();
      edit.remove(w.volume, path);
      if (w.selected < 0 && !w.folders.empty()) {
        w.folders.pop_back();
      }
      return "Deleted " + path + ".";
    });
    return;
  } else if (action == "discard") {
    w.edit.reset();
    list_media_folder(true);
    v.note = "The changes are gone; the image is as it was.";
  } else if (action == "save_changes" && w.edit) {
    try {
      const auto image = w.edit->image();
      host::save_over(w.path, *w.medium->data, image);
      w.edit.reset();
      w.medium = std::make_shared<media::Medium>(host::open_image(w.path));
      list_media_folder(true);
      v.note = "Saved. The image as it was first is beside it, as " + utf8(w.path.filename()) + ".bak.";
    } catch (const std::exception& e) {
      v.note = std::string("Not saved: ") + e.what();
    }
  } else if (action == "volume") {
    w.volume = i;
    list_media_folder(true);
  } else if (action == "row") {
    look_at_media_file(index);
  } else if (action == "up" && !w.folders.empty()) {
    w.folders.pop_back();
    list_media_folder(false);
  } else if (action == "files") {
    v.page = MediaTool::Page::Files;
    if (w.selected >= 0) {
      look_at_media_file(w.selected);
    }
  } else if (action == "convert") {
    v.page = MediaTool::Page::Convert;
    w.target = nullptr;
    w.conversion = {};
  } else if (action == "create") {
    v.page = MediaTool::Page::Create;
  } else if (action == "blank" && i < media::blanks().size()) {
    w.blank = &media::blanks()[i];
  } else if (action == "format" && w.medium && i < media::targets_for(*w.medium).size()) {
    w.target = media::targets_for(*w.medium)[i];
    try {
      w.conversion = media::convert(*w.medium, *w.target);
    } catch (const std::exception& e) {
      v.note = std::string(w.target->name) + ": " + e.what() + ".";
      w.target = nullptr;
      w.conversion = {};
    }
  }
  show_media_tool();
}

MediaTool::Callbacks App::media_tool_callbacks() {
  return {
      .act = [this](const std::string& action, int index) { media_tool_action(action, index); },
      .close = {},
  };
}

} // namespace vitrine::frontend
