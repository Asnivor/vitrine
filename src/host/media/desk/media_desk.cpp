// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/desk/media_desk.h"

#include "host/media/image_tool.h"
#include "host/media/recent_media.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <format>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kRows = 1000;               // drawn at a time
constexpr std::uint64_t kPreviewBytes = 4u << 20; // a larger file isn't read just to be looked at
constexpr std::size_t kRecent = 12;
constexpr std::string_view kRecentKey = "media_tool/recent";

constexpr const char* kReopen = "media_tool/reopen";
constexpr const char* kLastOpen = "media_tool/open";

// Every extension a disk, tape or the like goes by, except those that belong to other programs as much as to machines,
// and mere numbers, which can be anything.
std::vector<std::string> associable_extensions() {
  constexpr auto kOthers =
      std::to_array<std::string_view>({"bin",  "txt", "zip", "gz",  "7z",  "rar", "lha", "lzh", "arc", "wav", "wv",
                                       "flac", "mp3", "exe", "com", "bas", "cue", "iso", "img", "ima", "raw", "rom",
                                       "dat",  "prg", "c",   "h",   "o",   "p",   "do",  "po",  "st",  "k7",  "sys"});
  std::set<std::string> all;
  for (const auto& f : media::formats()) {
    auto rest = f.extensions;
    while (!rest.empty()) {
      const auto one = rest.substr(0, rest.find(' '));
      rest.remove_prefix(std::min(rest.size(), one.size() + 1));
      const bool number = std::ranges::all_of(one, [](char c) { return c >= '0' && c <= '9'; });
      if (!number && std::ranges::find(kOthers, one) == kOthers.end()) {
        all.emplace(one);
      }
    }
  }
  return {all.begin(), all.end()};
}

std::string files_text(std::size_t n) { return std::format("{} file{}", n, n == 1 ? "" : "s"); }

} // namespace

MediaDesk::MediaDesk(Config& config, Dialogs dialogs, Around around)
    : config_(config), dialogs_(std::move(dialogs)), around_(std::move(around)) {
  if (around_.associations != nullptr) {
    extensions_ = associable_extensions();
  }
}

MediaDesk::~MediaDesk() {
  if (job_.valid()) {
    stop_ = true;
    job_.wait();
  }
}

// ---- what is open, and where it is shown ----

MediaDesk::Held* MediaDesk::held(int id) {
  const auto it = std::ranges::find_if(media_, [&](const auto& h) { return h->id == id; });
  return it != media_.end() ? it->get() : nullptr;
}

OpenMedium* MediaDesk::open_in(const Place& place) {
  auto* h = held(place.id);
  return h != nullptr ? h->open.get() : nullptr;
}

const media::FilingSystem* MediaDesk::filing(const Place& place) {
  const auto* open = open_in(place);
  return open != nullptr ? open->files(place.volume) : nullptr;
}

// Whether files, or a tape's blocks, can be added to what it shows and taken off it.
bool MediaDesk::changeable(const Place& place) {
  auto* open = open_in(place);
  if (open == nullptr) {
    return false;
  }
  if (const auto* f = open->medium().format(); f != nullptr && f->kind == media::Kind::Tape) {
    return open->tape() != nullptr;
  }
  const auto* files = open->files(place.volume);
  return files != nullptr && files->can_change() && open->disk() != nullptr && open->disk()->can_change(place.volume);
}

void MediaDesk::open(const Paths& files) {
  if (job_.valid()) {
    return; // it may be reading the one that is shown
  }
  view_.page = Page::Files;
  std::string failed;
  int shown = -1;
  for (const auto& path : files) {
    std::error_code none;
    const auto there =
        std::ranges::find_if(media_, [&](const auto& h) { return fs::equivalent(h->open->path(), path, none); });
    if (there != media_.end()) {
      shown = (*there)->id;
      continue;
    }
    try {
      auto h = std::make_unique<Held>();
      h->open = std::make_shared<OpenMedium>(path);
      h->id = ++last_id_;
      shown = h->id;
      media_.push_back(std::move(h));
      remember(path);
    } catch (const std::exception& e) {
      failed += (failed.empty() ? "" : "  ") + to_utf8(path.filename()) + ": " + e.what() + ".";
    }
  }
  view_.note = failed;
  if (shown >= 0) {
    show_in(active_, shown);
  }
  stale_ = true;
}

void MediaDesk::take(const Paths& files) {
  if (job_.valid() || !view_.question.empty() || !view_.copy_title.empty()) {
    return;
  }
  const auto image = [](const fs::path& path) {
    std::error_code none;
    try {
      return !fs::is_directory(path, none) && open_image(path).format() != nullptr;
    } catch (const std::exception&) {
      return false;
    }
  };
  if (view_.page == Page::Files && changeable(place()) && !std::ranges::all_of(files, image)) {
    view_.note.clear();
    add_files(active_, files, folder_path(place()));
    stale_ = true;
    return;
  }
  open(files);
}

void MediaDesk::remember(const fs::path& file) {
  std::error_code none;
  const auto whole = fs::absolute(file, none);
  config_.set_string_list(kRecentKey,
                          add_recent(config_.get_string_list(kRecentKey), to_utf8(none ? file : whole), kRecent));
  if (dialogs_.keep_config) {
    dialogs_.keep_config();
  }
}

// A medium in a pane, as it was left there.
void MediaDesk::show_in(std::size_t pane, int id) {
  auto& now = panes_[pane];
  if (now.id == id) {
    return;
  }
  if (now.id >= 0) {
    left_[pane][now.id] = now;
  }
  const auto before = left_[pane].find(id);
  if (before != left_[pane].end()) {
    now = before->second;
    list(now, false);
  } else {
    now = {};
    now.id = id;
    (void)changeable(now); // what changes it reads its files anew, so that comes before they are listed
    if (auto* open = open_in(now)) {
      const auto& volumes = open->medium().volumes;
      const auto readable = std::ranges::find_if(volumes, [](const media::Volume& v) { return v.files != nullptr; });
      now.volume = readable != volumes.end() ? static_cast<std::size_t>(readable - volumes.begin()) : 0;
      now.blocks = readable == volumes.end() && open->tape() != nullptr;
    }
    list(now, true);
  }
  look();
}

// What the open folder holds, or (`from_top`) the volume. What was picked stays so, where it is still there.
void MediaDesk::list(Place& place, bool from_top) {
  std::set<std::string> names;
  if (!from_top) {
    for (const auto n : place.picked) {
      if (!place.blocks && n < place.files.size()) {
        names.insert(place.files[n].name);
      }
    }
  }
  if (from_top) {
    place.folders.clear();
    place.cursor = place.anchor = 0;
    place.most = kRows;
  }
  place.files.clear();
  place.picked.clear();
  place.count = 0;
  auto* open = open_in(place);
  if (open == nullptr) {
    return;
  }
  if (place.blocks) {
    place.count = open->tape() != nullptr ? open->tape()->size() : 0;
  } else if (const auto* files = open->files(place.volume)) {
    try {
      // the way down again by its names: a change may have moved the folders
      std::optional<media::FileEntry> folder;
      for (std::size_t n = 0; n < place.folders.size(); ++n) {
        const auto inside = files->list(folder ? &*folder : nullptr);
        const auto it = std::ranges::find_if(
            inside, [&](const media::FileEntry& e) { return e.folder && e.name == place.folders[n]; });
        if (it == inside.end()) {
          place.folders.resize(n);
          break;
        }
        folder = *it;
      }
      place.files = files->list(folder ? &*folder : nullptr);
    } catch (const std::exception& e) {
      view_.note = e.what();
    }
    place.count = place.files.size();
    for (std::size_t n = 0; n < place.files.size(); ++n) {
      if (names.contains(place.files[n].name)) {
        place.picked.insert(n);
      }
    }
  }
  place.cursor = std::min(place.cursor, place.count == 0 ? 0 : place.count - 1);
  place.anchor = std::min(place.anchor, place.cursor);
}

void MediaDesk::list_all(int id) {
  for (auto& p : panes_) {
    if (p.id == id) {
      list(p, false);
    }
  }
  look();
  if (bytes_ && closer_ != nullptr && held(id) != nullptr && held(id)->open == closer_) {
    try {
      bytes_->read_again();
    } catch (const std::exception&) { // the file it showed isn't there now
      bytes_.reset();
      if (view_.page == Page::Bytes) {
        view_.page = Page::Files;
      }
    }
  }
}

std::string MediaDesk::folder_path(const Place& place) const {
  std::string joined;
  for (const auto& f : place.folders) {
    joined += (joined.empty() ? "" : "/") + f;
  }
  return joined;
}

std::string MediaDesk::path_of(const Place& place, std::size_t row) const {
  const auto folder = folder_path(place);
  return folder.empty() ? place.files.at(row).name : folder + "/" + place.files.at(row).name;
}

// The rows that are picked, from the top.
std::vector<std::size_t> MediaDesk::chosen(const Place& place) const {
  return {place.picked.begin(), place.picked.end()};
}

void MediaDesk::enter(std::size_t pane, std::size_t row) {
  auto& p = panes_[pane];
  active_ = pane;
  if (p.blocks || row >= p.files.size()) {
    return;
  }
  if (!p.files[row].folder) {
    pick(pane, row, ' ');
    show_file(row);
    return;
  }
  p.folders.push_back(p.files[row].name);
  p.picked.clear();
  p.cursor = p.anchor = 0;
  p.most = kRows;
  list(p, false);
  look();
}

void MediaDesk::up(std::size_t pane) {
  auto& p = panes_[pane];
  active_ = pane;
  if (p.folders.empty()) {
    return;
  }
  const auto from = p.folders.back();
  p.folders.pop_back();
  p.picked.clear();
  p.most = kRows;
  list(p, false);
  const auto it = std::ranges::find_if(p.files, [&](const media::FileEntry& e) { return e.name == from; });
  p.cursor = p.anchor = it != p.files.end() ? static_cast<std::size_t>(it - p.files.begin()) : 0;
  look();
}

void MediaDesk::pick(std::size_t pane, std::size_t row, char how) {
  auto& p = panes_[pane];
  active_ = pane;
  if (row >= p.count) {
    return;
  }
  if (how == '+') {
    if (!p.picked.erase(row)) {
      p.picked.insert(row);
    }
    p.anchor = row;
  } else {
    p.picked.clear();
    if (how != '-') {
      p.anchor = row;
    }
    for (auto n = std::min(p.anchor, row); n <= std::max(p.anchor, row); ++n) {
      p.picked.insert(n);
    }
  }
  p.cursor = row;
  p.most = std::max(p.most, row + 1);
  look();
}

void MediaDesk::move_cursor(int by, bool extend) {
  auto& p = place();
  if (p.count == 0) {
    return;
  }
  const auto last = static_cast<std::int64_t>(p.count) - 1;
  const bool first = p.picked.empty(); // the first key only shows where it is
  const auto to = first ? static_cast<std::int64_t>(p.cursor) : static_cast<std::int64_t>(p.cursor) + by;
  pick(active_, static_cast<std::size_t>(std::clamp<std::int64_t>(to, 0, last)), extend ? '-' : ' ');
}

// What is known of the one file that is picked, and a look at it.
void MediaDesk::look() {
  view_.selected.clear();
  view_.selected_about.clear();
  view_.preview.clear();
  view_.thumbnail.reset();
  stale_ = true;
  auto& p = place();
  auto* open = open_in(p);
  if (open == nullptr || p.picked.size() != 1) {
    return;
  }
  const auto n = *p.picked.begin();
  if (p.blocks) {
    const auto& piece = open->tape()->piece(n);
    const auto info = media::describe(piece);
    view_.selected = info.name;
    view_.selected_about = info.about;
    if (info.pause_ms >= 0 && info.size != 0) {
      view_.selected_about += std::format("  ·  then {} ms of silence", info.pause_ms);
    }
    if (info.checked) {
      view_.selected_about += info.good ? "  ·  its check is right" : "  ·  its check is wrong";
    }
    look_at(p, n);
    return;
  }
  const auto& e = p.files.at(n);
  view_.selected = e.name;
  std::string problem;
  if (e.folder) {
    problem = "folder";
  } else if (e.size > kPreviewBytes) {
    problem = "too large to show here";
  } else {
    try {
      const auto data = open->files(p.volume)->read(e);
      problem = data.problem.empty() && !data.bad.empty() ? "parts of it can't be read" : data.problem;
      look_at(p, n);
    } catch (const std::exception& x) {
      problem = x.what();
    }
  }
  for (const auto& part :
       {e.folder ? std::string{} : std::format("{} bytes", e.size), e.kind, e.date, e.attributes, e.comment, problem}) {
    if (!part.empty()) {
      view_.selected_about += (view_.selected_about.empty() ? "" : "  ·  ") + part;
    }
  }
}

// ---- changing it ----

// Changes what the active pane shows, in memory, and lists it again. `apply` says how it went.
void MediaDesk::change(const std::function<std::string(OpenMedium&)>& apply) {
  auto* open = open_in(place());
  if (open == nullptr) {
    return;
  }
  if (!changeable(place())) {
    view_.note =
        open->why_not().empty() ? "The files on this can't be changed yet." : "Not done: " + open->why_not() + ".";
    stale_ = true;
    return;
  }
  std::string note;
  try {
    note = apply(*open);
  } catch (const std::exception& e) {
    note = std::string("Not done: ") + e.what() + ".";
  }
  list_all(place().id);
  view_.note = note;
}

void MediaDesk::delete_picked() {
  const auto rows = chosen(place());
  if (rows.empty()) {
    view_.note = "Pick a file first.";
    return;
  }
  change([&](OpenMedium& open) {
    auto& p = place();
    if (p.blocks) {
      open.tape()->remove(rows);
      p.picked.clear();
      return std::format("Deleted {} block{}.", rows.size(), rows.size() == 1 ? "" : "s");
    }
    if (open.disk() == nullptr) {
      throw std::runtime_error("a tape's files are changed as blocks: show those");
    }
    auto& disk = *open.disk();
    // a folder goes with all that is in it
    const std::function<void(const std::string&)> remove = [&](const std::string& path) {
      const auto entry = media::find_file(*open.files(p.volume), path);
      if (entry && entry->folder) {
        for (const auto& inside : open.files(p.volume)->list(&*entry)) {
          remove(path + "/" + inside.name);
        }
      }
      disk.remove(p.volume, path);
    };
    std::vector<std::string> paths;
    for (const auto n : rows) {
      paths.push_back(path_of(p, n));
    }
    disk.step(paths.size() == 1 ? "Delete " + paths[0] : "Delete " + files_text(paths.size()), [&] {
      for (const auto& path : paths) {
        remove(path);
      }
    });
    p.picked.clear();
    return paths.size() == 1 ? "Deleted " + paths[0] + "." : "Deleted " + files_text(paths.size()) + ".";
  });
}

void MediaDesk::rename_picked(const std::string& name) {
  change([&](OpenMedium& open) {
    auto& p = place();
    const auto rows = chosen(p);
    if (p.blocks) {
      if (rows.size() != 1) {
        throw std::runtime_error("pick one block");
      }
      open.tape()->set_title(rows[0], name);
      return std::string("Renamed. Its check is put right too.");
    }
    if (open.disk() == nullptr) {
      throw std::runtime_error("a tape's files are changed as blocks: show those");
    }
    if (rows.size() != 1) {
      throw std::runtime_error("pick one file");
    }
    const auto now = open.disk()->rename(p.volume, path_of(p, rows[0]), name);
    p.files[rows[0]].name = now; // so that it stays picked
    return "Its name is now " + now + ".";
  });
}

// ---- copying ----

void MediaDesk::start_copy(std::size_t from, std::size_t to, const std::string& into, std::optional<std::size_t> at) {
  auto& source = panes_[from];
  auto& target = panes_[to];
  auto* open = open_in(source);
  auto* other = open_in(target);
  if (open == nullptr || other == nullptr) {
    view_.note = "Open a second image to copy to.";
    return;
  }
  const auto rows = chosen(source);
  if (rows.empty()) {
    view_.note = "Pick what to copy first.";
    return;
  }
  if (!changeable(target)) {
    view_.note =
        other->name() + " can't be changed" + (other->why_not().empty() ? " yet." : ": " + other->why_not() + ".");
    return;
  }
  Waiting copy;
  copy.to = target.id;
  copy.volume = target.volume;
  copy.folder = into;
  if (auto* tape = other->tape()) {
    const auto after = target.blocks && !target.picked.empty() ? *target.picked.rbegin() + 1 : tape->size();
    copy.at = at.value_or(after);
  }
  try {
    if (source.blocks) {
      for (const auto n : rows) {
        copy.pieces.push_back(open->tape()->piece(n));
      }
      const auto& mine = copy.pieces.front().format;
      if (other->tape() == nullptr) {
        // blocks onto a disk: the files that they make up
        throw std::runtime_error("a disk has files, not blocks: show the tape's files and copy those");
      }
      copy.from = mine;
    } else {
      std::vector<media::FileEntry> entries;
      for (const auto n : rows) {
        entries.push_back(source.files.at(n));
      }
      copy.from = filing(source)->name();
      copy.files = media::gather(*filing(source), entries);
    }
    try_copy(std::move(copy));
  } catch (const std::exception& e) {
    view_.note = std::string("Not copied: ") + e.what() + ".";
  }
}

void MediaDesk::add_files(std::size_t to, const Paths& files, const std::string& into) {
  auto& target = panes_[to];
  auto* open = open_in(target);
  if (open == nullptr) {
    return;
  }
  if (!changeable(target)) {
    view_.note =
        open->name() + " can't be changed" + (open->why_not().empty() ? " yet." : ": " + open->why_not() + ".");
    return;
  }
  Waiting copy;
  copy.to = target.id;
  copy.volume = target.volume;
  copy.folder = into;
  if (const auto* tape = open->tape()) {
    copy.at = target.blocks && !target.picked.empty() ? *target.picked.rbegin() + 1 : tape->size();
  }
  try {
    for (const auto& f : files) {
      copy.files.push_back(gather_from_disk(f));
    }
    try_copy(std::move(copy));
  } catch (const std::exception& e) {
    view_.note = std::string("Not added: ") + e.what() + ".";
  }
}

namespace {

media::CopyReport copy_to(OpenMedium& to, const std::vector<media::CopySource>& files,
                          const std::vector<media::TapePiece>& pieces, const std::string& from, std::size_t volume,
                          const std::string& folder, std::size_t at, media::CopyMode mode) {
  if (auto* tape = to.tape()) {
    return pieces.empty() ? media::copy_files(files, from, *tape, at, mode)
                          : media::copy_blocks(pieces, *tape, at, mode);
  }
  if (to.disk() == nullptr) {
    throw std::runtime_error(to.why_not());
  }
  return media::copy_files(files, from, *to.disk(), volume, folder, mode);
}

} // namespace

// The copy as a trial. If all of it goes and nothing is lost, it is made; else the window says what would be, and
// waits.
void MediaDesk::try_copy(Waiting copy) {
  auto* h = held(copy.to);
  if (h == nullptr) {
    return;
  }
  auto report =
      copy_to(*h->open, copy.files, copy.pieces, copy.from, copy.volume, copy.folder, copy.at, media::CopyMode::Trial);
  // the trial has left the disk as it was, but what was listed of it is out of date
  list_all(copy.to);
  if (copy.from.empty()) { // this computer's own files keep their dates; it isn't news that a copy hasn't one
    for (auto& i : report.items) {
      std::erase(i.lost, "its date");
    }
  }
  waiting_ = std::move(copy);
  if (!report.loses()) {
    do_copy();
    return;
  }
  view_.copy.clear();
  for (const auto& i : report.items) {
    CopyLine line{i.name, i.becomes, "", i.becomes.empty() && !i.problem.empty()};
    line.lost = line.refused ? i.problem : "";
    if (!line.refused) {
      for (const auto& l : i.lost) {
        line.lost += (line.lost.empty() ? "without " : ", ") + l;
      }
      line.lost += i.problem.empty() ? "" : (line.lost.empty() ? "" : "; ") + ("damaged: " + i.problem);
    }
    view_.copy.push_back(std::move(line));
  }
  view_.can_copy = report.copied != 0;
  view_.copy_title = report.refused == 0  ? std::format("{} can't hold everything about these files", h->open->name())
                     : report.copied == 0 ? std::format("None of these can go on {}", h->open->name())
                                          : std::format("{} of these can't go on {}", report.refused, h->open->name());
  stale_ = true;
}

void MediaDesk::do_copy() {
  if (!waiting_) {
    return;
  }
  const auto copy = std::move(*waiting_);
  waiting_.reset();
  view_.copy_title.clear();
  view_.copy.clear();
  auto* h = held(copy.to);
  if (h == nullptr) {
    return;
  }
  std::string note;
  try {
    const auto report =
        copy_to(*h->open, copy.files, copy.pieces, copy.from, copy.volume, copy.folder, copy.at, media::CopyMode::Do);
    const auto what = copy.pieces.empty() ? files_text(static_cast<std::size_t>(report.copied))
                                          : std::format("{} block{}", report.copied, report.copied == 1 ? "" : "s");
    note = std::format("{} {} to {}{}. Save the changes to keep {}.", copy.from.empty() ? "Added" : "Copied", what,
                       h->open->name(), report.refused != 0 ? std::format("; {} left out", report.refused) : "",
                       report.copied == 1 ? "it" : "them");
  } catch (const std::exception& e) {
    note = std::string("Not copied: ") + e.what() + ".";
  }
  list_all(copy.to);
  view_.note = note;
}

void MediaDesk::move_blocks(std::size_t pane, std::size_t to) {
  active_ = pane;
  const auto rows = chosen(place());
  if (!place().blocks || rows.empty()) {
    return;
  }
  change([&](OpenMedium& open) {
    const auto at = open.tape()->move(rows, to);
    auto& p = place();
    p.picked.clear();
    p.cursor = p.anchor = at;
    return std::string{};
  });
  auto& p = place();
  for (std::size_t n = 0; n < rows.size() && p.cursor + n < p.count; ++n) {
    p.picked.insert(p.cursor + n);
  }
  look();
}

// ---- closing and saving ----

void MediaDesk::ask(std::string question, std::vector<std::pair<std::string, std::function<void()>>> answers) {
  view_.question = std::move(question);
  view_.answers.clear();
  answers_.clear();
  for (auto& [label, action] : answers) {
    view_.answers.push_back(std::move(label));
    answers_.push_back(std::move(action));
  }
  stale_ = true;
}

bool MediaDesk::unsaved() const {
  return std::ranges::any_of(media_, [](const auto& h) { return h->open->changed(); });
}

bool MediaDesk::may_close() {
  if (!unsaved()) {
    return true;
  }
  const auto n = std::ranges::count_if(media_, [](const auto& h) { return h->open->changed(); });
  ask(n == 1 ? "One image has changes that aren't saved." : std::format("{} images have changes that aren't saved.", n),
      {{n == 1 ? "Save it and close" : "Save them all and close",
        [this] {
          for (const auto& h : media_) {
            if (h->open->changed()) {
              save_medium(h->id);
            }
          }
          if (!unsaved() && dialogs_.close) {
            dialogs_.close();
          }
        }},
       {"Close without saving",
        [this] {
          for (const auto& h : media_) {
            h->open->discard();
          }
          for (auto& p : panes_) {
            list(p, false);
          }
          look();
          if (dialogs_.close) {
            dialogs_.close();
          }
        }},
       {"Keep it open", {}}});
  return false;
}

void MediaDesk::close_medium(int id) {
  auto* h = held(id);
  if (h == nullptr) {
    return;
  }
  if (!h->open->changed()) {
    drop_medium(id);
    return;
  }
  ask(h->open->name() + " has changes that aren't saved.", {{"Save them",
                                                             [this, id] {
                                                               save_medium(id);
                                                               if (auto* now = held(id);
                                                                   now != nullptr && !now->open->changed()) {
                                                                 drop_medium(id);
                                                               }
                                                             }},
                                                            {"Close it without them", [this, id] { drop_medium(id); }},
                                                            {"Keep it open", {}}});
}

void MediaDesk::drop_medium(int id) {
  const auto it = std::ranges::find_if(media_, [&](const auto& h) { return h->id == id; });
  if (it == media_.end()) {
    return;
  }
  const auto n = static_cast<std::size_t>(it - media_.begin());
  media_.erase(it);
  for (std::size_t pane = 0; pane < panes_.size(); ++pane) {
    left_[pane].erase(id);
    if (panes_[pane].id == id) {
      panes_[pane] = {};
      if (!media_.empty()) {
        show_in(pane, media_[std::min(n, media_.size() - 1)]->id);
      }
    }
  }
  if (waiting_ && waiting_->to == id) {
    waiting_.reset();
    view_.copy_title.clear();
  }
  view_.page = Page::Files;
  look();
}

void MediaDesk::save_medium(int id) {
  auto* h = held(id);
  if (h == nullptr) {
    return;
  }
  try {
    h->open->save();
    view_.note = "Saved. The image as it was first is beside it, as " + to_utf8(h->open->path().filename()) + ".bak.";
  } catch (const std::exception& e) {
    view_.note = "Not saved: " + std::string(e.what()) + ".";
  }
  list_all(id);
}

fs::path MediaDesk::folder_for(const char* key) const { return to_path(config_.get_string(key, "")); }

void MediaDesk::keep_folder(const char* key, const fs::path& folder) {
  config_.set_string(key, to_utf8(folder));
  if (dialogs_.keep_config) {
    dialogs_.keep_config();
  }
}

// A new file from what was made, where the user says.
void MediaDesk::save_as(std::string_view extension, std::string_view kind, const std::string& stem,
                        media::Conversion made) {
  if (!dialogs_.save) {
    return;
  }
  const auto end = std::string(extension);
  dialogs_.save(std::string(kind), end, folder_for(kFiles) / to_path(stem + "." + end),
                [this, made = std::move(made), end](fs::path to) {
                  if (to.extension().empty()) {
                    to += "." + end;
                  }
                  try {
                    for (const auto& file : media::output_files(made, to)) {
                      save_new_file(file);
                    }
                    keep_folder(kFiles, to.parent_path());
                    open({to});
                    view_.note = "Saved " + to_utf8(to) + ". It is open here.";
                  } catch (const std::exception& e) {
                    view_.note = std::string("Not saved: ") + e.what() + ".";
                  }
                  stale_ = true;
                });
}

// The picked files, or all there is, into a folder of this computer's.
void MediaDesk::save_files(bool all) {
  if (!dialogs_.folder || filing(place()) == nullptr) {
    return;
  }
  dialogs_.folder(folder_for(kFiles), [this, all](const fs::path& folder) {
    auto& p = place();
    const auto* files = filing(p);
    const auto* open = open_in(p);
    if (job_.valid() || files == nullptr) {
      return;
    }
    keep_folder(kFiles, folder);
    // some files; or what is listed, in a folder with the image's name
    std::vector<media::FileEntry> what;
    auto to = folder;
    if (!all && !p.blocks && !p.picked.empty()) {
      for (const auto n : p.picked) {
        what.push_back(p.files.at(n));
      }
      for (const auto n : p.picked) { // a file's resource fork comes along, unless it is picked itself
        const auto* fork = media::resource_fork(p.files, p.files.at(n));
        if (fork != nullptr && std::ranges::none_of(what, [&](const auto& e) { return e.name == fork->name; })) {
          what.push_back(*fork);
        }
      }
    } else {
      to /= to_path(media::safe_file_name(p.folders.empty() ? to_utf8(open->path().stem()) : p.folders.back()));
      if (p.folders.empty() && open->medium().volumes.size() > 1) {
        to /= to_path(media::safe_file_name(open->medium().volumes[p.volume].name));
      }
      if (!p.blocks) {
        what = p.files;
      } else {
        what = files->list();
      }
    }
    saved_ = 0;
    said_ = -1;
    stop_ = false;
    // nothing changes the medium while this runs: act() does nothing but stop it
    job_ = std::async(std::launch::async, [this, keep = held(p.id)->open, files, what = std::move(what), to] {
      int damaged = 0;
      try {
        for (const auto& one : what) {
          if (stop_) {
            break;
          }
          const auto into = one.folder ? to / to_path(media::safe_file_name(one.name)) : to;
          host::save_files(*files, &one, into, [&](const SavedFile& f) {
            ++saved_;
            damaged += f.problem.empty() ? 0 : 1;
            return !stop_;
          });
        }
      } catch (const std::exception& e) {
        return std::format("Stopped after {}: {}.", saved_.load(), e.what());
      }
      return std::format("{} {} to {}.{}", stop_ ? "Stopped: saved" : "Saved",
                         files_text(static_cast<std::size_t>(saved_.load())), to_utf8(to),
                         damaged == 0 ? "" : std::format(" {} of them came out damaged.", damaged));
    });
    stale_ = true;
  });
}

void MediaDesk::choose_format(std::size_t n) {
  auto* open = open_in(place());
  if (open == nullptr) {
    return;
  }
  const auto targets = media::targets_for(open->medium());
  if (n >= targets.size()) {
    return;
  }
  target_ = targets[n];
  try {
    conversion_ = media::convert(open->medium(), *target_);
  } catch (const std::exception& e) {
    view_.note = std::string(target_->name) + ": " + e.what() + ".";
    target_ = nullptr;
    conversion_ = {};
  }
}

// ---- the program it is in ----

void MediaDesk::open_last() {
  if (!config_.get_bool(kReopen, false)) {
    return;
  }
  Paths files;
  for (const auto& f : config_.get_string_list(kLastOpen)) {
    std::error_code none;
    if (const auto path = to_path(f); fs::is_regular_file(path, none)) { // one that has gone isn't missed
      files.push_back(path);
    }
  }
  if (!files.empty()) {
    open(files);
  }
}

void MediaDesk::keep_open_files() {
  std::vector<std::string> files;
  for (const auto& h : media_) {
    files.push_back(to_utf8(h->open->path()));
  }
  config_.set_string_list(kLastOpen, files);
}

fs::path MediaDesk::shown() const {
  const auto it = std::ranges::find_if(media_, [&](const auto& h) { return h->id == panes_[active_].id; });
  return it != media_.end() ? (*it)->open->path() : fs::path{};
}

// The first is the program's own; the rest are the extensions.
void MediaDesk::switch_setting(std::size_t n) {
  if (n == 0) {
    config_.set_bool(kReopen, !config_.get_bool(kReopen, false));
    if (dialogs_.keep_config) {
      dialogs_.keep_config();
    }
    return;
  }
  if (n > extensions_.size() || around_.associations == nullptr) {
    return;
  }
  auto& all = *around_.associations;
  const auto& extension = extensions_[n - 1];
  try {
    if (all.state(extension) == FileAssociations::State::Ours) {
      all.give_back(extension);
    } else {
      all.take(extension);
      if (all.state(extension) != FileAssociations::State::Ours) {
        view_.note = "Your system keeps its own choice for ." + extension +
                     " files. Right-click one, pick Open with, and choose Vitrine Media there.";
      }
    }
    all.announce();
  } catch (const std::exception& e) {
    view_.note = std::string("Not changed: ") + e.what() + ".";
  }
}

// All of them back; or all that no other program has.
void MediaDesk::associate_all(bool on) {
  if (around_.associations == nullptr) {
    return;
  }
  auto& all = *around_.associations;
  int others = 0;
  try {
    for (const auto& extension : extensions_) {
      const auto state = all.state(extension);
      if (on && state == FileAssociations::State::Free) {
        all.take(extension);
      } else if (!on) {
        all.give_back(extension);
      }
      others += state == FileAssociations::State::Others ? 1 : 0;
    }
  } catch (const std::exception& e) {
    view_.note = std::string("Not all of them: ") + e.what() + ".";
  }
  all.announce();
  if (on && others != 0 && view_.note.empty()) {
    view_.note = std::format("{} kinds open with other programs and were left alone. Click one to take it.", others);
  }
}

// ---- what was clicked ----

void MediaDesk::act_all(std::string_view steps) {
  while (!steps.empty()) {
    const auto one = steps.substr(0, steps.find(','));
    steps.remove_prefix(std::min(steps.size(), one.size() + 1));
    const auto colon = one.find(':');
    auto name = one.substr(0, colon);
    const auto value = colon == std::string_view::npos ? std::string{} : std::string(one.substr(colon + 1));
    if (name == "type") {
      set_typed(value);
      view_.typed = value;
      stale_ = true;
      continue;
    }
    if (name == "parts") {
      set_partitions(value);
      view_.parts = value;
      stale_ = true;
      continue;
    }
    if (name == "key") {
      (void)key(value);
      continue;
    }
    int pane = -1;
    if (const auto at = name.find('@'); at != std::string_view::npos) {
      pane = std::atoi(std::string(name.substr(at + 1)).c_str());
      name = name.substr(0, at);
    }
    act(name, std::atoi(value.c_str()), pane);
  }
}

void MediaDesk::act(std::string_view action, int index, int pane) {
  stale_ = true;
  if (action == "stop") {
    stop_ = true;
    return;
  }
  if (job_.valid()) {
    return; // the image is being read
  }
  const auto i = static_cast<std::size_t>(std::max(0, index));
  const auto n = pane < 0 ? active_ : static_cast<std::size_t>(std::min(pane, 1));
  auto& v = view_;
  if (action == "answer") {
    auto answers = std::exchange(answers_, {});
    v.question.clear();
    v.answers.clear();
    if (i < answers.size() && answers[i]) {
      answers[i]();
    }
    return;
  }
  if (!v.question.empty()) {
    return; // it wants its answer first
  }
  if (action == "copy_yes") {
    do_copy();
    return;
  }
  if (action == "copy_no") {
    waiting_.reset();
    v.copy_title.clear();
    v.copy.clear();
    return;
  }
  if (!v.copy_title.empty()) {
    return;
  }
  if (action == "byte_rows") { // the window has room for so many
    byte_rows_ = index;
    if (bytes_) {
      bytes_->set_rows(byte_rows_);
    }
    return;
  }
  // what goes on elsewhere is to have what was typed
  if (v.page == Page::Bytes &&
      (action == "tab" || action == "close_tab" || action == "files" || action == "create" || action == "settings" ||
       action == "save_changes" || action == "save_copy" || action == "undo" || action == "redo" || action == "map" ||
       action == "split" || action == "check" || action == "checksums" || action == "whole_folder" ||
       action == "format_volume") &&
      !leave_bytes()) {
    return;
  }
  v.note.clear();
  if (action != "name" && action != "drag") {
    v.naming.clear();
  }
  if (action == "drag") { // a row is being dragged, with the others picked if it is one of them
    dragged_from_ = n;
    if (!panes_[n].picked.contains(i)) {
      pick(n, i, ' ');
    }
    active_ = n;
  } else if (action == "row" || action == "row_add" || action == "row_to") {
    pick(n, i, action == "row" ? ' ' : action == "row_add" ? '+' : '-');
  } else if (action == "enter") {
    enter(n, i);
  } else if (action == "up") {
    up(n);
  } else if (action == "pane") {
    active_ = n;
    look();
  } else if (action == "more") {
    panes_[n].most += kRows;
  } else if (action == "tab") {
    if (i < media_.size()) {
      v.page = Page::Files;
      show_in(n, media_[i]->id);
      look();
    }
  } else if (action == "close_tab") {
    if (i < media_.size()) {
      close_medium(media_[i]->id);
    }
  } else if (action == "split") {
    split_ = !split_;
    if (split_) {
      const auto& first = panes_[0];
      const auto other = std::ranges::find_if(media_, [&](const auto& h) { return h->id != first.id; });
      if (panes_[1].id < 0 && !media_.empty()) {
        show_in(1, other != media_.end() ? (*other)->id : first.id);
      }
      v.page = Page::Files;
    } else {
      if (active_ == 1) {
        std::swap(panes_[0], panes_[1]);
        std::swap(left_[0], left_[1]);
      }
      active_ = 0;
    }
    look();
  } else if (action == "volume") {
    active_ = n;
    panes_[n].volume = i;
    panes_[n].blocks = false;
    list(panes_[n], true);
    look();
  } else if (action == "blocks" || action == "file_list") {
    active_ = n;
    auto* open = open_in(panes_[n]);
    panes_[n].blocks = action == "blocks" && open != nullptr && open->tape() != nullptr;
    list(panes_[n], true);
    look();
  } else if (action == "copy") {
    if (split_) {
      start_copy(active_, 1 - active_, folder_path(panes_[1 - active_]), std::nullopt);
    } else {
      v.note = "Show two side by side to copy between them.";
    }
  } else if (action == "drop") { // onto a pane, and there a row (from 1), or none of them (0)
    const auto from = dragged_from_;
    auto into = folder_path(panes_[n]);
    std::optional<std::size_t> at;
    if (i > 0) {
      if (panes_[n].blocks) {
        at = i - 1;
      } else if (i <= panes_[n].files.size() && panes_[n].files[i - 1].folder) {
        into += (into.empty() ? "" : "/") + panes_[n].files[i - 1].name;
      } else if (from == n) {
        return; // let go where it was
      }
    } else if (panes_[n].blocks) {
      at = panes_[n].count;
    }
    if (from == n && panes_[n].blocks) {
      move_blocks(n, at.value_or(0));
    } else if (from != n || into != folder_path(panes_[n])) {
      start_copy(from, n, into, at);
    }
  } else if (action == "drop_tab") { // onto another medium's tab: to its top, or its end
    if (i < media_.size() && media_[i]->id != panes_[dragged_from_].id) {
      const auto from = dragged_from_;
      if (!split_) {
        split_ = true;
      }
      const auto to = 1 - from;
      show_in(to, media_[i]->id);
      active_ = from;
      start_copy(from, to, folder_path(panes_[to]), std::nullopt);
    }
  } else if (action == "earlier" || action == "later") {
    const auto rows = chosen(place());
    if (!rows.empty() && place().blocks) {
      if (action == "later" && rows.back() + 1 < place().count) {
        move_blocks(active_, rows.back() + 2);
      } else if (action == "earlier" && rows.front() > 0) {
        move_blocks(active_, rows.front() - 1);
      }
    }
  } else if (action == "fix_check") {
    change([&](OpenMedium& open) {
      const auto rows = chosen(place());
      if (!place().blocks || rows.empty()) {
        throw std::runtime_error("pick a block first");
      }
      open.tape()->step("Put checks right", [&] {
        for (const auto row : rows) {
          open.tape()->fix_check(row);
        }
      });
      return std::string("Put right.");
    });
  } else if (action == "select_all") {
    auto& p = place();
    for (std::size_t row = 0; row < p.count; ++row) {
      p.picked.insert(row);
    }
    look();
  } else if (action == "open") {
    if (dialogs_.open) {
      dialogs_.open(folder_for(kImages), [this](const Paths& files) {
        if (!files.empty()) {
          keep_folder(kImages, files.front().parent_path());
        }
        open(files);
      });
    }
  } else if (action == "recent") {
    const auto list = config_.get_string_list(kRecentKey);
    if (i < list.size()) {
      open({to_path(list[i])});
    }
  } else if (action == "add") {
    if (dialogs_.open) {
      dialogs_.open(folder_for(kFiles), [this, n](const Paths& files) {
        add_files(n, files, folder_path(panes_[n]));
        stale_ = true;
      });
    }
  } else if (action == "folder" || action == "rename") {
    const auto& p = place();
    const auto rows = chosen(p);
    if (action == "folder") {
      v.naming = "folder";
      v.typed = "";
    } else if (rows.size() != 1) {
      v.note = rows.empty() ? "Pick a file first." : "Pick one of them to rename.";
    } else if (p.blocks) {
      v.naming = "block";
      v.typed = media::describe(open_in(p)->tape()->piece(rows[0])).title;
    } else {
      v.naming = "file";
      v.typed = p.files[rows[0]].name;
    }
    if (v.typed) {
      typed_ = *v.typed;
    }
  } else if (action == "name" && !v.naming.empty()) {
    const auto naming = std::exchange(v.naming, {});
    if (naming == "find" || naming == "goto" || naming == "bytes" || naming == "fill") {
      named_closer(naming);
    } else if (naming == "format") {
      format_shown(typed_);
    } else if (naming == "pause") {
      set_pause(typed_);
    } else if (naming == "folder") {
      change([&](OpenMedium& open) {
        if (open.disk() == nullptr) {
          throw std::runtime_error("a tape has no folders");
        }
        return "Made " + open.disk()->make_folder(place().volume, folder_path(place()), typed_) + ".";
      });
    } else {
      rename_picked(typed_);
    }
  } else if (action == "delete") {
    delete_picked();
  } else if (action == "undo" || action == "redo") {
    if (auto* open = open_in(place())) {
      const auto what = action == "undo" ? open->undo_name() : open->redo_name();
      if (!what.empty()) {
        action == "undo" ? open->undo() : open->redo();
        list_all(place().id);
        v.note = (action == "undo" ? "Taken back: " : "Done again: ") + what + ".";
      }
    }
  } else if (action == "discard") {
    if (auto* open = open_in(place())) {
      open->discard();
      list_all(place().id);
      v.note = "The changes are gone; the image is as it was.";
    }
  } else if (action == "save_changes") {
    save_medium(place().id);
  } else if (action == "save_copy") {
    if (auto* open = open_in(place())) {
      try {
        const auto name = open->name();
        const auto dot = name.rfind('.');
        const auto* f = open->medium().format();
        save_as(dot != std::string::npos ? name.substr(dot + 1) : "img", f != nullptr ? f->name : "Image",
                to_utf8(open->path().stem()) + " (changed)", {.image = open->image()});
      } catch (const std::exception& e) {
        v.note = std::string("Not saved: ") + e.what() + ".";
      }
    }
  } else if (action == "save_file" || action == "save_all") {
    save_files(action == "save_all");
  } else if (action == "files") {
    v.page = Page::Files;
  } else if (action == "convert") {
    if (open_in(place()) != nullptr) {
      v.page = Page::Convert;
      target_ = nullptr;
      conversion_ = {};
    }
  } else if (action == "format" && v.page == Page::Convert) {
    choose_format(i);
  } else if (action == "save_converted") {
    if (target_ != nullptr && conversion_.possible()) {
      save_as(target_->extension, target_->name, to_utf8(open_in(place())->path().stem()), conversion_);
    }
  } else if (action == "run" || action == "pass_on") {
    const auto file = shown();
    const bool run = action == "run";
    if (file.empty() || (run ? around_.run == nullptr : around_.pass_on == nullptr)) {
      return;
    }
    if (open_in(place())->changed()) {
      v.note = "Save the changes first: the other program reads the file.";
      return;
    }
    try {
      if (run) {
        around_.run(file);
      } else {
        around_.pass_on({file});
      }
    } catch (const std::exception& e) {
      v.note = std::string("Not started: ") + e.what() + ".";
    }
  } else if (action == "settings" && around_.associations != nullptr) {
    v.page = Page::Settings;
  } else if (action == "setting") {
    switch_setting(i);
  } else if (action == "associate_all" || action == "associate_none") {
    associate_all(action == "associate_all");
  } else if (action == "create") {
    v.page = Page::Create;
    v.typed = "";
  } else if (action == "blank" && i < media::blanks().size()) {
    blank_ = &media::blanks()[i];
    if (blank_->sized) {
      blank_size_ = std::clamp(blank_size_, blank_->least, blank_->most);
    }
  } else if (action == "save_blank" && blank_ != nullptr) {
    save_blank();
  } else if (!act_jobs(action, i) && !act_show(action, i) && !act_sound(action, i)) {
    (void)act_closer(action, i);
  }
}

bool MediaDesk::key(std::string_view name) {
  if (!view_.question.empty()) {
    if (name == "Return") {
      act("answer", 0);
    } else if (name == "Escape") {
      act("answer", static_cast<int>(answers_.size()) - 1); // the last keeps things as they are
    }
    return true;
  }
  if (!view_.copy_title.empty()) {
    if (name == "Return" && view_.can_copy) {
      act("copy_yes");
    } else if (name == "Escape") {
      act("copy_no");
    }
    return true;
  }
  if (!view_.naming.empty()) {
    if (name == "Return") {
      act("name");
      return true;
    }
    if (name == "Escape") {
      act("no_name");
      return true;
    }
    return false; // the text field's
  }
  struct Key {
    std::string_view key, action;
  };
  static constexpr auto kAlways = std::to_array<Key>({{"Ctrl+O", "open"},
                                                      {"Ctrl+N", "create"},
                                                      {"Ctrl+Z", "undo"},
                                                      {"Ctrl+Y", "redo"},
                                                      {"Ctrl+Shift+Z", "redo"},
                                                      {"Ctrl+S", "save_changes"},
                                                      {"Ctrl+Shift+S", "save_copy"},
                                                      {"Ctrl+D", "split"}});
  static constexpr auto kInFiles = std::to_array<Key>({{"Delete", "delete"},
                                                       {"F2", "rename"},
                                                       {"F5", "copy"},
                                                       {"F7", "folder"},
                                                       {"Backspace", "up"},
                                                       {"Ctrl+A", "select_all"},
                                                       {"Insert", "add"},
                                                       {"F3", "bytes"},
                                                       {"F4", "map"},
                                                       {"F6", "check"},
                                                       {"F9", "compare"},
                                                       {"Ctrl+F", "find"},
                                                       {"Alt+Up", "earlier"},
                                                       {"Alt+Down", "later"}});
  const auto find = [&](const auto& keys) {
    const auto it = std::ranges::find(keys, name, &Key::key);
    return it != std::ranges::end(keys) ? it->action : std::string_view{};
  };
  if (const auto action = find(kAlways); !action.empty()) {
    act(action);
    return true;
  }
  if (name == "Ctrl+W" || name == "Ctrl+Tab" || name == "Ctrl+Shift+Tab") {
    const auto it = std::ranges::find_if(media_, [&](const auto& h) { return h->id == place().id; });
    if (it != media_.end()) {
      const auto count = static_cast<std::ptrdiff_t>(media_.size());
      const auto at = it - media_.begin();
      act(name == "Ctrl+W" ? "close_tab" : "tab",
          static_cast<int>(name == "Ctrl+W" ? at : (at + (name == "Ctrl+Tab" ? 1 : count - 1)) % count));
    }
    return true;
  }
  if (key_show(name) || key_sound(name) || key_closer(name)) {
    stale_ = true;
    return true;
  }
  if (view_.page != Page::Files) {
    if (name == "Escape") {
      act("files");
      return true;
    }
    return false;
  }
  if (const auto action = find(kInFiles); !action.empty()) {
    act(action);
    return true;
  }
  const bool extend = name.starts_with("Shift+");
  const auto plain = extend ? name.substr(6) : name;
  constexpr int kPage = 18, kAll = 1 << 30;
  const int by = plain == "Up"         ? -1
                 : plain == "Down"     ? 1
                 : plain == "PageUp"   ? -kPage
                 : plain == "PageDown" ? kPage
                 : plain == "Home"     ? -kAll
                 : plain == "End"      ? kAll
                                       : 0;
  if (by != 0) {
    view_.note.clear();
    move_cursor(by, extend);
    return true;
  }
  if (name == "Return" || name == "Right") {
    enter(active_, place().cursor);
    return true;
  }
  if (name == "Left") {
    up(active_);
    return true;
  }
  if (name == "Tab" && split_) {
    act("pane", 0, static_cast<int>(1 - active_));
    return true;
  }
  return false;
}

bool MediaDesk::update() {
  if (job_.valid()) {
    if (job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      view_.note = job_.get();
      if (const auto finish = std::exchange(finish_, nullptr)) {
        view_.note = finish();
      }
      doing_.clear();
      stale_ = true;
    } else if (const int n = saved_; doing_.empty() && n / 10 != said_) {
      said_ = n / 10;
      view_.note = std::format("Saving… {} files", n);
      stale_ = true;
    } else if (!doing_.empty() && of_ != 0 && n != said_) {
      said_ = n;
      view_.note = std::format("{}… {} of {}", doing_, n + 1, of_.load());
      stale_ = true;
    }
  }
  if (playing_) { // the line that goes along moves
    stale_ = true;
    playing_ = around_.played && around_.played() >= 0;
  }
  return stale_;
}

} // namespace vitrine::host
