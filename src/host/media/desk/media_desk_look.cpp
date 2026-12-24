// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A closer look at what is open: a disk's tracks, the bytes of it or of what is on it, searching, and two compared.

#include "host/media/desk/media_desk.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine::host {
namespace {

constexpr std::uint64_t kSmall = 16u << 20; // what is read while the user waits
constexpr std::size_t kMostFound = 500;
constexpr std::size_t kMostLines = 400;
constexpr std::size_t kMostRanges = 5000;
constexpr std::size_t kShownBytes = 8;

std::string counted(std::uint64_t n, std::string_view what) {
  return std::format("{} {}{}", n, what, n == 1 ? "" : "s");
}

std::string track_name(const media::MapTrack& t) {
  return std::floor(t.number) == t.number ? std::format("{:.0f}", t.number) : std::format("{:.1f}", t.number);
}

std::string hex(std::span<const std::uint8_t> bytes) {
  std::string out;
  for (const auto b : bytes) {
    out += std::format("{}{:02X}", out.empty() ? "" : " ", b);
  }
  return out;
}

// A place as it is written: 1234, or in hex as &4D2, $4D2 or 0x4D2.
std::uint64_t parse_place(std::string_view text) {
  while (!text.empty() && text.front() == ' ') {
    text.remove_prefix(1);
  }
  while (!text.empty() && text.back() == ' ') {
    text.remove_suffix(1);
  }
  int base = 10;
  for (const std::string_view mark : {"&", "$", "0x", "0X"}) {
    if (base == 10 && text.starts_with(mark)) {
      text.remove_prefix(mark.size());
      base = 16;
    }
  }
  std::uint64_t place = 0;
  const auto end = text.data() + text.size();
  if (const auto r = std::from_chars(text.data(), end, place, base); r.ec != std::errc{} || r.ptr != end) {
    throw std::runtime_error("write a place as 1234, or as &4D2 in hex");
  }
  return place;
}

} // namespace

void MediaDesk::run_job(bool small, std::string doing, std::function<Finish()> work) {
  if (small) {
    try {
      view_.note = work()();
    } catch (const std::exception& e) {
      view_.note = std::string("It didn't work: ") + e.what() + ".";
    }
    return;
  }
  stop_ = false;
  saved_ = of_ = 0;
  said_ = -1;
  doing_ = std::move(doing);
  view_.note = doing_ + "…";
  job_ = std::async(std::launch::async, [this, work = std::move(work)] {
    try {
      finish_ = work();
    } catch (const std::exception& e) {
      return std::string("It didn't work: ") + e.what() + ".";
    }
    return std::string{};
  });
}

// ---- the tracks ----

void MediaDesk::show_map() {
  auto* h = held(place().id);
  if (h == nullptr) {
    return;
  }
  try {
    if (closer_ != h->open || !map_) {
      map_ = media::disk_map(h->open->medium());
      map_track_ = map_sector_ = -1;
      map_drawn_.reset();
    }
    view_.map.round = config_.get_bool("media/round_disk", false);
    closer_ = h->open;
    view_.page = Page::Map;
  } catch (const std::exception& e) {
    view_.note = std::string("No tracks to show: ") + e.what() + ".";
  }
}

std::string MediaDesk::sector_at(std::uint64_t place) {
  if (!map_) {
    try {
      map_ = media::disk_map(closer_->medium());
    } catch (const std::exception&) {
      map_ = media::DiskMap{}; // it has none, and isn't asked again
    }
    map_track_ = map_sector_ = -1;
  }
  for (const auto& t : map_->tracks) {
    for (const auto& s : t.sectors) {
      if (s.at && place >= *s.at && place < *s.at + static_cast<std::uint64_t>(s.bytes)) {
        return map_->sides > 1 ? std::format("Track {}, side {}, sector {}", track_name(t), t.side, s.number)
                               : std::format("Track {}, sector {}", track_name(t), s.number);
      }
    }
  }
  return {};
}

// ---- the bytes ----

void MediaDesk::show_bytes(BytePage page) {
  auto* h = held(place().id);
  if (closer_ != h->open) {
    closer_ = h->open;
    map_.reset();
    found_.clear();
  }
  bytes_ = std::move(page);
  bytes_->set_rows(byte_rows_);
  view_.page = Page::Bytes;
}

bool MediaDesk::leave_bytes() {
  if (!bytes_ || bytes_->waiting() == 0) {
    return true;
  }
  try {
    bytes_->apply();
    list_all(place().id);
    return true;
  } catch (const std::exception& e) {
    view_.note = std::string("What was typed can't be kept: ") + e.what() + ".";
    stale_ = true;
    return false;
  }
}

void MediaDesk::find_everywhere() {
  const media::SearchPattern pattern(looked_for_);
  const auto open = closer_;
  run_job(open->medium().size <= kSmall, "Looking through the files", [this, open, pattern] {
    auto hits = media::find_in_files(open->medium(), pattern, kMostFound, &stop_);
    return Finish([this, hits = std::move(hits)]() mutable {
      found_ = std::move(hits);
      return found_.empty()                ? std::string("It is in none of the files.")
             : found_.size() >= kMostFound ? std::format("The first {} places.", kMostFound)
                                           : counted(found_.size(), "place") + " in the files.";
    });
  });
}

void MediaDesk::named_closer(const std::string& what) {
  if (!bytes_) {
    return;
  }
  try {
    if (what == "find") {
      const media::SearchPattern pattern(typed_); // is it one?
      looked_for_ = typed_;
      found_.clear();
      if (!bytes_->find(pattern, false)) {
        view_.note = "It isn't here.";
      }
    } else if (what == "goto") {
      const auto place = parse_place(typed_);
      if (place >= bytes_->size()) {
        throw std::runtime_error(std::format("it ends at &{:X}", bytes_->size() - 1));
      }
      bytes_->go(place, false);
    } else {
      const auto bytes = media::parse_bytes(typed_);
      if (what == "bytes") {
        bytes_->write(bytes);
      } else if (bytes.size() == 1) {
        bytes_->fill(bytes[0]);
      } else {
        throw std::runtime_error("fill takes one byte, such as &E5");
      }
    }
  } catch (const std::exception& e) {
    view_.note = std::string("No: ") + e.what() + ".";
  }
}

// ---- two compared ----

void MediaDesk::compare_panes() {
  if (!split_) {
    view_.note = "Show two side by side to compare them.";
    return;
  }
  std::array<std::string, 2> files;
  for (std::size_t n = 0; n < 2; ++n) {
    auto* h = held(panes_[n].id);
    if (h == nullptr) {
      view_.note = "Open something on each side to compare the two.";
      return;
    }
    compared_[n] = {h->open, panes_[n].volume, {}};
    const auto& p = panes_[n];
    if (!p.blocks && p.picked.size() == 1 && !p.files[*p.picked.begin()].folder) {
      files[n] = path_of(p, *p.picked.begin());
    }
  }
  compared_files_.clear();
  whole_.reset();
  inside_.reset();
  view_.page = Page::Compare;
  if (!files[0].empty() && !files[1].empty()) {
    compare_two_files(files[0], files[1]);
    return;
  }
  const auto bytes_of = [](const Compared& c) -> std::shared_ptr<const media::Source> {
    const auto& m = c.open->medium();
    return m.sectors != nullptr ? m.sectors
           : m.data != nullptr  ? std::make_shared<media::MemorySource>(*m.data)
                                : std::shared_ptr<const media::Source>{};
  };
  const std::array<std::shared_ptr<const media::Source>, 2> bytes = {bytes_of(compared_[0]), bytes_of(compared_[1])};
  if (bytes[0] == nullptr || bytes[1] == nullptr) {
    view_.page = Page::Files;
    view_.note = "One of them is too large to be compared.";
    return;
  }
  const auto pair = compared_;
  run_job(bytes[0]->size() + bytes[1]->size() <= kSmall, "Comparing them", [this, pair, bytes] {
    auto differences = media::compare_bytes(*bytes[0], *bytes[1], kMostRanges, &stop_);
    std::vector<media::FileCompared> list;
    const auto *one = pair[0].open->files(pair[0].volume), *two = pair[1].open->files(pair[1].volume);
    if (one != nullptr && two != nullptr) {
      list = media::compare_files(*one, *two, &stop_);
    }
    return Finish([this, bytes, differences = std::move(differences), list = std::move(list)]() mutable {
      whole_ = Differences{bytes, std::move(differences)};
      compared_files_ = std::move(list);
      return std::string(stop_ ? "Stopped: this is as far as it went." : "");
    });
  });
}

void MediaDesk::compare_two_files(const std::string& first, const std::string& second) {
  compared_[0].path = first;
  compared_[1].path = second;
  Differences found;
  for (std::size_t n = 0; n < 2; ++n) {
    const auto* files = compared_[n].open->files(compared_[n].volume);
    const auto entry = files != nullptr ? media::find_file(*files, compared_[n].path) : std::nullopt;
    if (!entry) {
      view_.note = "\"" + compared_[n].path + "\" isn't on it any more.";
      return;
    }
    found.bytes[n] = std::make_shared<media::MemorySource>(files->read(*entry).bytes);
  }
  found.where = media::compare_bytes(*found.bytes[0], *found.bytes[1], kMostRanges);
  inside_ = std::move(found);
}

// ---- what was clicked ----

bool MediaDesk::act_closer(std::string_view action, std::size_t i) {
  auto& v = view_;
  auto* h = held(place().id);
  if (action == "map") {
    show_map();
  } else if (action == "map_round") {
    view_.map.round = !view_.map.round;
    config_.set_bool("media/round_disk", view_.map.round);
  } else if (action == "map_track" && map_ && i < map_->tracks.size()) {
    map_track_ = static_cast<int>(i);
    map_sector_ = map_->tracks[i].sectors.empty() ? -1 : 0;
  } else if (action == "map_sector" && map_ && map_track_ >= 0 &&
             i < map_->tracks[static_cast<std::size_t>(map_track_)].sectors.size()) {
    map_sector_ = static_cast<int>(i);
  } else if (action == "map_bytes" && map_ && map_track_ >= 0 && map_sector_ >= 0 && h != nullptr) {
    const auto& s = map_->tracks[static_cast<std::size_t>(map_track_)].sectors[static_cast<std::size_t>(map_sector_)];
    if (s.at) {
      const auto at = *s.at;
      const auto count = static_cast<std::uint64_t>(s.bytes);
      try {
        show_bytes(BytePage::of_disk(h->open));
        bytes_->pick(at, count);
        from_map_ = true;
      } catch (const std::exception& e) {
        v.note = std::string(e.what()) + ".";
      }
    }
  } else if ((action == "bytes" || action == "disk_bytes") && h != nullptr) {
    try {
      const auto& p = place();
      const auto rows = chosen(p);
      const bool whole = action == "disk_bytes" || rows.empty();
      if (!whole && !p.blocks && p.files[rows[0]].folder) {
        throw std::runtime_error("a folder has no bytes to show: open it, or pick a file");
      }
      show_bytes(whole      ? BytePage::of_disk(h->open)
                 : p.blocks ? BytePage::of_block(h->open, rows[0])
                            : BytePage::of_file(h->open, p.volume, path_of(p, rows[0])));
      from_map_ = false;
    } catch (const std::exception& e) {
      v.note = std::string("No bytes to show: ") + e.what() + ".";
    }
  } else if (action == "find" && h != nullptr) {
    if (v.page != Page::Bytes) { // on the disk as a whole, or in the file that is picked
      (void)act_closer("bytes", 0);
    }
    if (v.page == Page::Bytes) {
      v.naming = "find";
      v.typed = looked_for_;
    }
  } else if (action == "compare") {
    compare_panes();
  } else if (v.page == Page::Compare) {
    if (action == "compare_up") {
      if (inside_ && whole_) {
        inside_.reset();
      } else {
        v.page = Page::Files;
      }
    } else if (action == "compare_line") {
      if (!inside_ && i < compared_files_.size()) {
        const auto path = compared_files_[i].path;
        if (compared_files_[i].result == media::FileCompared::Result::Different && !compared_files_[i].folder) {
          compare_two_files(path, path);
        }
      }
    }
  } else if (v.page == Page::Bytes && bytes_) {
    if (action == "byte" || action == "byte_to") {
      const auto rows = bytes_->rows(); // counted from the first that is shown
      bytes_->go((rows.empty() ? 0 : rows.front().at) + i, action == "byte_to");
    } else if (action == "byte_down" || action == "byte_up") {
      bytes_->scroll(static_cast<std::int64_t>(i) * (action == "byte_up" ? -1 : 1));
    } else if (action == "byte_place") { // in thousandths
      bytes_->scroll_to(static_cast<double>(i) / 1000);
    } else if (action == "goto" || action == "type_bytes" || action == "fill") {
      v.naming = action == "type_bytes" ? "bytes" : std::string(action);
      v.typed = "";
    } else if ((action == "next" || action == "previous") && !looked_for_.empty()) {
      if (!bytes_->find(media::SearchPattern(looked_for_), action == "previous")) {
        v.note = "It isn't here.";
      }
    } else if (action == "find_all" && !looked_for_.empty()) {
      find_everywhere();
    } else if (action == "found" && i < found_.size() && h != nullptr) {
      const auto hit = found_[i];
      if (leave_bytes()) {
        try {
          show_bytes(BytePage::of_file(h->open, hit.volume, hit.path));
          bytes_->pick(hit.hit.at, media::SearchPattern(looked_for_).size());
        } catch (const std::exception& e) {
          v.note = std::string(e.what()) + ".";
        }
      }
    } else if (action == "apply") {
      if (leave_bytes()) {
        v.note = "Changed. The file on this computer is as it was until you save.";
      }
    } else if (action == "forget") {
      bytes_->forget();
    } else if (action == "bytes_back") {
      if (leave_bytes()) {
        v.page = from_map_ ? Page::Map : Page::Files;
      }
    } else {
      return false;
    }
  } else {
    return false;
  }
  if (v.typed) {
    typed_ = *v.typed;
  }
  return true;
}

bool MediaDesk::key_closer(std::string_view name) {
  if (view_.page == Page::Map && map_ && !map_->tracks.empty()) {
    const auto tracks = static_cast<int>(map_->tracks.size());
    const auto sectors = [&] {
      return map_track_ < 0 ? 0 : static_cast<int>(map_->tracks[static_cast<std::size_t>(map_track_)].sectors.size());
    };
    if (name == "Up" || name == "Down" || name == "PageUp" || name == "PageDown") {
      const int by = (name.starts_with("Page") ? 10 : 1) * std::max(1, map_->sides) * (name.ends_with("Up") ? -1 : 1);
      map_track_ = map_track_ < 0 ? 0 : std::clamp(map_track_ + by, 0, tracks - 1);
      map_sector_ = sectors() == 0 ? -1 : std::clamp(map_sector_, 0, sectors() - 1);
    } else if (name == "Left" || name == "Right") {
      map_track_ = std::max(0, map_track_);
      map_sector_ += name == "Left" ? -1 : 1;
      if (map_sector_ < 0 || map_sector_ >= sectors()) { // on to the next track, or back to the one before
        map_track_ = std::clamp(map_track_ + (name == "Left" ? -1 : 1), 0, tracks - 1);
        map_sector_ = name == "Left" ? sectors() - 1 : sectors() == 0 ? -1 : 0;
      }
    } else if (name == "Return" || name == "F3") {
      act("map_bytes");
    } else {
      return false;
    }
    return true;
  }
  if (view_.page == Page::Bytes && bytes_) {
    static constexpr auto kKeys =
        std::to_array<std::pair<std::string_view, std::string_view>>({{"Ctrl+F", "find"},
                                                                      {"F3", "next"},
                                                                      {"Shift+F3", "previous"},
                                                                      {"Ctrl+G", "goto"},
                                                                      {"Return", "apply"},
                                                                      {"Escape", "bytes_back"},
                                                                      {"Insert", "type_bytes"},
                                                                      {"F4", "map"}});
    if (const auto it = std::ranges::find(kKeys, name, [](const auto& k) { return k.first; }); it != kKeys.end()) {
      act(it->second);
      return true;
    }
    if (bytes_->key(name)) {
      view_.note.clear();
      return true;
    }
    if (name.size() == 1 && !bytes_->can_change()) {
      view_.note = "It can't be changed: " + bytes_->why_not() + ".";
      return true;
    }
    return false;
  }
  if (view_.page == Page::Compare && name == "Escape") {
    act("compare_up");
    return true;
  }
  return false;
}

// ---- what is shown of it ----

void MediaDesk::show_closer(View& v) {
  auto* h = held(place().id);
  const auto* f = h != nullptr ? h->open->medium().format() : nullptr;
  v.can_map = f != nullptr && f->kind == media::Kind::Disk && h->open->medium().data != nullptr;
  v.can_compare = split_ && panes_[0].id >= 0 && panes_[1].id >= 0;
  if ((v.page == Page::Map || v.page == Page::Bytes || (v.page == Page::Report && checked_)) &&
      (h == nullptr || h->open != closer_)) {
    v.page = Page::Files; // what it was of is closed, or another is shown
  }
  if (v.page == Page::Map && map_) {
    auto& m = v.map;
    m.about = map_->about;
    m.legend = map_->recorded ? "As the image recorded it" : "A plain image: where the sectors were isn't recorded";
    for (const auto& [n, what] : {std::pair{map_->bad, "damaged"},
                                  {map_->weak, "weak"},
                                  {map_->deleted, "deleted"},
                                  {map_->missing, "without data"}}) {
      if (n != 0) {
        m.legend += std::format("  ·  {} {}", n, what);
      }
    }
    m.tracks = map_->tracks;
    if (const std::pair picked(map_track_, map_sector_); m.round && map_drawn_ != picked) {
      constexpr int kSize = 720;
      m.sides = {};
      for (int side = 0; side < std::min(map_->sides, 2); ++side) {
        m.sides[static_cast<std::size_t>(side)] =
            std::make_shared<const media::Picture>(media::disk_picture(*map_, side, kSize, map_track_, map_sector_));
      }
      map_drawn_ = picked;
    }
    m.track = map_track_;
    m.sector = map_sector_;
    m.selected.clear();
    m.facts.clear();
    m.has_bytes = false;
    if (map_track_ >= 0) {
      const auto& t = map_->tracks[static_cast<std::size_t>(map_track_)];
      m.selected = std::format("Track {}{}", track_name(t), map_->sides > 1 ? std::format(", side {}", t.side) : "");
      m.facts.push_back(t.encoding.empty() && t.sectors.empty()
                            ? std::string("Nothing is recorded on it")
                            : counted(t.sectors.size(), "sector") + (t.encoding.empty() ? "" : ", " + t.encoding) +
                                  (t.bytes != 0 ? std::format(", {} bytes round", t.bytes) : ""));
      if (map_->recorded && t.unusual) {
        m.facts.push_back("Not like most of the tracks");
      }
      if (map_sector_ >= 0 && map_sector_ < static_cast<int>(t.sectors.size())) {
        const auto& s = t.sectors[static_cast<std::size_t>(map_sector_)];
        m.selected += std::format(", sector {}", s.number);
        m.facts.push_back(s.has_data ? counted(static_cast<std::uint64_t>(s.bytes), "byte")
                                     : "An ID with no data after it");
        if (map_->recorded) {
          m.facts.push_back(s.size_code >= 0 ? std::format("ID: track {}, side {}, sector {}, size {}", s.track, s.head,
                                                           s.number, s.size_code)
                                             : std::format("ID: track {}, sector {}", s.track, s.number));
          m.facts.push_back(!s.id_ok     ? "The ID's check is wrong"
                            : !s.data_ok ? "The data's check is wrong"
                            : s.has_data ? "Its checks are right"
                                         : "The ID's check is right");
        } else if (!s.data_ok) {
          m.facts.push_back("It can't be read whole");
        }
        if (s.weak) {
          m.facts.push_back("Weak: it reads differently each time");
        }
        if (s.deleted) {
          m.facts.push_back("Marked as deleted data");
        }
        if (s.gap >= 0) {
          m.facts.push_back(std::format("{} bytes to the next one", s.gap));
        }
        m.has_bytes = s.at.has_value();
      }
    }
  } else {
    const bool round = v.map.round;
    v.map = {};
    v.map.round = round;
    map_drawn_.reset();
  }
  if (v.page == Page::Bytes && bytes_) {
    auto& b = v.bytes;
    b.title = bytes_->title();
    b.where = bytes_->what() == BytePage::What::Disk ? sector_at(bytes_->picked().first) : "";
    b.problem = bytes_->can_change() ? "" : "It can only be looked at: " + bytes_->why_not() + ".";
    b.rows = bytes_->rows();
    b.facts = bytes_->about_cursor();
    b.place = bytes_->top_part();
    b.waiting = static_cast<int>(bytes_->waiting());
    b.looked_for = looked_for_;
    b.found.clear();
    for (const auto& hit : found_) {
      b.found.push_back(
          {hit.path, std::format("&{:X}{}{}", hit.hit.at, hit.hit.characters.empty() ? "" : ", ", hit.hit.characters),
           bytes_->title() == hit.path && bytes_->picked().first == hit.hit.at});
    }
  } else {
    v.bytes = {};
  }
  if (v.page == Page::Compare && (whole_ || inside_)) {
    show_ranges();
  } else {
    v.compare = {};
  }
}

void MediaDesk::show_ranges() {
  auto& c = view_.compare;
  c = {};
  const auto& [bytes, d] = inside_ ? *inside_ : *whole_;
  const bool list_files = !inside_ && !compared_files_.empty();
  c.inside = inside_ && whole_;
  const auto name = [&](const Compared& of) {
    return inside_ ? of.path + "  on  " + of.open->name() : of.open->name();
  };
  c.first = name(compared_[0]);
  c.second = name(compared_[1]);
  c.about = d.same() ? "They are the same, byte for byte."
            : d.different == 0
                ? std::format("The shorter is the start of the longer: {} and {} bytes.", d.first_size, d.second_size)
                : std::format("{} of {} bytes differ{}.", d.different, std::min(d.first_size, d.second_size),
                              d.first_size != d.second_size
                                  ? std::format("; one has {} and the other {}", d.first_size, d.second_size)
                                  : "");
  if (list_files) {
    using Result = media::FileCompared::Result;
    const auto same = std::ranges::count(compared_files_, Result::Same, &media::FileCompared::result);
    c.about += std::format(" {} of {} files and folders are the same.", same, compared_files_.size());
    for (const auto& file : compared_files_) {
      if (c.lines.size() >= kMostLines) {
        break;
      }
      const auto r = file.result;
      c.lines.push_back({file.path + (file.folder ? "/" : ""),
                         r == Result::FirstOnly    ? "only on the first"
                         : r == Result::SecondOnly ? "only on the second"
                                                   : file.about,
                         "", "",
                         r == Result::Same        ? "same"
                         : r == Result::Different ? "different"
                         : r == Result::FirstOnly ? "first"
                                                  : "second",
                         r == Result::Different && !file.folder});
    }
    c.more = static_cast<int>(compared_files_.size() - c.lines.size());
    return;
  }
  for (const auto& range : d.ranges) {
    if (c.lines.size() >= kMostLines) {
      break;
    }
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(range.length, kShownBytes));
    const auto* const rest = range.length > kShownBytes ? " …" : "";
    c.lines.push_back({std::format("&{:X}", range.offset), counted(range.length, "byte"),
                       hex(bytes[0]->bytes(range.offset, count)) + rest,
                       hex(bytes[1]->bytes(range.offset, count)) + rest, "different", false});
  }
  c.more = static_cast<int>(d.ranges.size() - c.lines.size());
}

} // namespace vitrine::host
