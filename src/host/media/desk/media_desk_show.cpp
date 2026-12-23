// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A file of a disk or a tape shown as what it is: a picture, a listing, text or a sound; and the look at it beside the
// files.

#include "host/media/desk/media_desk.h"
#include "host/media/image_tool.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine::host {
namespace {

constexpr const char* kFiles = "paths/media_tool"; // as the files themselves are saved
constexpr std::size_t kPreviewLines = 128;
constexpr std::size_t kShownLines = 1000; // more is slow to lay out, and is saved as text to be read
constexpr std::uint64_t kLargest = 64u << 20;

} // namespace

std::shared_ptr<FileView> MediaDesk::view_of(const Place& p, std::size_t row) {
  auto* open = open_in(p);
  if (open == nullptr) {
    throw std::runtime_error("nothing is open");
  }
  media::FileAbout about;
  if (p.blocks) {
    const auto& piece = open->tape()->piece(row);
    const auto info = media::describe(piece);
    auto bytes = std::span(piece.raw).subspan(info.at, info.size);
    if (info.checked && bytes.size() > 2) { // what it is comes first, and its check last
      bytes = bytes.subspan(1, bytes.size() - 2);
    }
    about.name = info.name;
    about.kind = "BASIC?"; // only the header before it knows: it is a program if all of it says so
    return std::make_shared<FileView>(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), std::move(about));
  }
  if (const auto* f = open->medium().format()) {
    about.machines = f->machines;
  }
  const auto& e = p.files.at(row);
  const auto* files = open->files(p.volume);
  if (e.folder || files == nullptr) {
    throw std::runtime_error("a folder has nothing to show");
  }
  if (e.size > kLargest) {
    throw std::runtime_error("it is too large to be shown");
  }
  about.name = e.name;
  about.kind = e.kind;
  about.system = files->name();
  return std::make_shared<FileView>(files->read(e).bytes, std::move(about));
}

void MediaDesk::look_at(const Place& p, std::size_t row) {
  const auto file = view_of(p, row);
  if (file->known()) {
    const auto kind = file->ways()[0].kind;
    if (kind == FileView::Kind::Picture) {
      try {
        view_.thumbnail = file->picture(0);
        return;
      } catch (const std::exception&) { // damaged: its bytes, then
        view_.thumbnail.reset();
      }
    } else if (kind != FileView::Kind::Sound) {
      view_.preview = file->lines(0, kPreviewLines);
      return;
    }
  }
  if (p.blocks) {
    const auto& piece = open_in(p)->tape()->piece(row);
    const auto info = media::describe(piece);
    view_.preview = preview(std::span(piece.raw).subspan(info.at, info.size), kPreviewLines).lines;
  } else {
    view_.preview = preview(open_in(p)->files(p.volume)->read(p.files.at(row)).bytes, kPreviewLines).lines;
  }
}

void MediaDesk::show_file(std::size_t row) {
  try {
    shown_ = view_of(place(), row);
    shown_row_ = row;
    closer_ = held(place().id)->open;
    map_.reset();
    stop_sound();
    view_.page = Page::Show;
    choose_way(0);
  } catch (const std::exception& e) {
    view_.note = std::string("Nothing to show: ") + e.what() + ".";
  }
}

void MediaDesk::choose_way(std::size_t way) {
  auto& s = view_.show;
  const auto& ways = shown_->ways();
  if (way >= ways.size()) {
    return;
  }
  s = {};
  s.title = shown_->name();
  s.about = shown_->about(way);
  for (std::size_t i = 0; i < ways.size(); ++i) {
    s.ways.push_back({ways[i].name, "", i == way});
  }
  s.sound = shown_->sound() != nullptr && around_.play != nullptr;
  s.tune = !place().blocks && is_tune(shown_->name()) && around_.run != nullptr;
  if (ways[way].kind == FileView::Kind::Picture) {
    try {
      s.picture = shown_->picture(way);
      s.about += std::format(", {} × {}", s.picture->width, s.picture->height);
    } catch (const std::exception& e) {
      s.problem = std::string("It can't be shown: ") + e.what() + ".";
    }
    return;
  }
  s.lines = shown_->lines(way, kShownLines + 1);
  if (s.lines.size() > kShownLines) {
    s.lines.pop_back();
    s.more = std::format("These are the first {} lines: save it to have them all.", kShownLines);
  }
}

bool MediaDesk::act_show(std::string_view action, std::size_t i) {
  if (action == "show") {
    const auto rows = chosen(place());
    if (rows.size() == 1) {
      show_file(rows[0]);
    } else {
      view_.note = "Pick one file to look at.";
    }
    return true;
  }
  if (view_.page != Page::Show || shown_ == nullptr) {
    return false;
  }
  const auto current = [&] {
    const auto it = std::ranges::find_if(view_.show.ways, &Choice::selected);
    return it == view_.show.ways.end() ? std::size_t{0} : static_cast<std::size_t>(it - view_.show.ways.begin());
  };
  if (action == "way") {
    choose_way(i);
  } else if (action == "next_way") {
    choose_way((current() + 1) % shown_->ways().size());
  } else if (action == "next_file" || action == "previous_file") { // folders are passed over
    const auto& p = place();
    const bool on = action == "next_file";
    const auto count = p.blocks ? p.count : p.files.size();
    for (auto row = shown_row_; on ? row + 1 < count : row > 0;) {
      row = on ? row + 1 : row - 1;
      if (p.blocks || !p.files[row].folder) {
        pick(active_, row, ' ');
        show_file(row);
        break;
      }
    }
  } else if (action == "play_shown" && view_.show.sound) {
    try {
      around_.play(shown_->sound()->samples, 1, shown_->sound()->rate);
      playing_ = true;
    } catch (const std::exception& e) {
      view_.note = std::string("Not played: ") + e.what() + ".";
    }
  } else if (action == "tune" && view_.show.tune) { // the jukebox reads files, so it is given one
    try {
      const auto& p = place();
      const auto data = open_in(p)->files(p.volume)->read(p.files.at(shown_row_));
      const auto folder = std::filesystem::temp_directory_path() / "vitrine-media";
      std::filesystem::create_directories(folder);
      const auto to = folder / to_path(media::safe_file_name(shown_->name()));
      std::filesystem::remove(to); // one played before
      save_new_file(to, data.bytes);
      around_.run(to);
    } catch (const std::exception& e) {
      view_.note = std::string("Not played: ") + e.what() + ".";
    }
  } else if (action == "save_shown" && dialogs_.save) {
    try {
      auto saved = shown_->saved(current());
      const auto end = saved.extension;
      dialogs_.save(saved.kind, end, folder_for(kFiles) / to_path(media::safe_file_name(shown_->name()) + "." + end),
                    [this, bytes = std::move(saved.bytes), end](std::filesystem::path to) {
                      if (to.extension().empty()) {
                        to += "." + end;
                      }
                      try {
                        save_new_file(to, bytes);
                        keep_folder(kFiles, to.parent_path());
                        view_.note = "Saved " + to_utf8(to) + ".";
                      } catch (const std::exception& e) {
                        view_.note = std::string("Not saved: ") + e.what() + ".";
                      }
                      stale_ = true;
                    });
    } catch (const std::exception& e) {
      view_.note = std::string("Not saved: ") + e.what() + ".";
    }
  } else {
    return false;
  }
  return true;
}

bool MediaDesk::key_show(std::string_view name) {
  if (view_.page != Page::Show) {
    return false;
  }
  if (name == "Space") {
    act(playing_ ? "stop_sound" : view_.show.sound ? "play_shown" : "next_file");
  } else if (name == "PageDown" || name == "Right") {
    act("next_file");
  } else if (name == "PageUp" || name == "Left") {
    act("previous_file");
  } else if (name == "Tab") {
    act("next_way");
  } else {
    return false;
  }
  return true;
}

void MediaDesk::show_shown(View& v) {
  const auto* open = open_in(place());
  if (v.page == Page::Show && (open == nullptr || open != closer_.get() || shown_ == nullptr)) {
    v.page = Page::Files;
  }
  if (v.page != Page::Show) {
    v.show = {};
    shown_.reset();
    return;
  }
  v.show.playing = playing_;
}

} // namespace vitrine::host
