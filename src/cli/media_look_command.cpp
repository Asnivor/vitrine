// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cli/media_look_command.h"

#include "host/media/desk/byte_page.h"
#include "host/media/desk/file_view.h"
#include "host/media/image_tool.h"
#include "media/look/compare.h"
#include "media/look/disk_map.h"
#include "media/look/disk_picture.h"
#include "media/sound/sample.h"
#include "media/sound/tape_sound.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>

namespace vitrine::cli {
namespace {

using nlohmann::json;

constexpr std::uint64_t kMostBytes = 1u << 20; // shown at once
constexpr std::size_t kMostHits = 10'000;

std::uint64_t number(std::string_view text, const char* what) {
  const auto whole = text;
  int base = 10;
  for (const std::string_view mark : {"&", "$", "0x"}) {
    if (base == 10 && text.starts_with(mark)) {
      text.remove_prefix(mark.size());
      base = 16;
    }
  }
  std::uint64_t n = 0;
  const auto end = text.data() + text.size();
  if (const auto r = std::from_chars(text.data(), end, n, base); r.ec != std::errc{} || r.ptr != end) {
    throw std::invalid_argument(std::string(what) + " expects a number, such as 512 or &200, not '" +
                                std::string(whole) + "'");
  }
  return n;
}

void print(const json& j) { std::printf("%s\n", j.dump(1, ' ', false, json::error_handler_t::replace).c_str()); }

std::size_t volume_of(const host::OpenMedium& medium, int part) {
  const auto count = medium.medium().volumes.size();
  for (std::size_t v = 0; v < count; ++v) {
    if (medium.files(v) != nullptr && (part == 0 || v + 1 == static_cast<std::size_t>(part))) {
      return v;
    }
  }
  throw std::runtime_error(medium.name() + ": no files on it that Vitrine can read");
}

int map(const MediaLookOptions& o) {
  const auto m = media::disk_map(host::open_image(host::to_path(o.file)));
  if (!o.to.empty()) { // the sides drawn round, next to each other
    constexpr int kSize = 900;
    const int sides = std::min(m.sides, 2);
    media::Picture both;
    both.width = kSize * sides;
    both.height = kSize;
    both.rgba.resize(static_cast<std::size_t>(both.width) * static_cast<std::size_t>(kSize));
    for (int side = 0; side < sides; ++side) {
      const auto one = media::disk_picture(m, side, kSize);
      for (int y = 0; y < kSize; ++y) {
        std::copy_n(one.rgba.begin() + static_cast<std::ptrdiff_t>(y) * kSize, kSize,
                    both.rgba.begin() + static_cast<std::ptrdiff_t>(y) * both.width + static_cast<std::ptrdiff_t>(side) * kSize);
      }
    }
    host::save_new_file(host::to_path(o.to), media::png_file(both));
    return 0;
  }
  if (o.json) {
    json tracks = json::array();
    for (const auto& t : m.tracks) {
      json sectors = json::array();
      for (const auto& s : t.sectors) {
        json j = {{"track", s.track},       {"head", s.head},   {"sector", s.number}, {"bytes", s.bytes},
                  {"deleted", s.deleted},   {"weak", s.weak},   {"id_ok", s.id_ok},   {"data_ok", s.data_ok},
                  {"has_data", s.has_data}, {"start", s.start}, {"length", s.length}, {"gap", s.gap}};
        if (s.size_code >= 0) {
          j["size_code"] = s.size_code;
        }
        if (s.at) {
          j["at"] = *s.at;
        }
        sectors.push_back(std::move(j));
      }
      tracks.push_back({{"number", t.number},
                        {"side", t.side},
                        {"encoding", t.encoding},
                        {"bytes", t.bytes},
                        {"unusual", t.unusual},
                        {"sectors", std::move(sectors)}});
    }
    print({{"about", m.about},
           {"recorded", m.recorded},
           {"bad", m.bad},
           {"weak", m.weak},
           {"deleted", m.deleted},
           {"missing", m.missing},
           {"tracks", std::move(tracks)}});
    return 0;
  }
  std::printf("%s%s\n", m.about.c_str(), m.recorded ? "" : " (a plain image: where they were isn't recorded)");
  std::printf("%d sectors: %d damaged, %d weak, %d deleted, %d without data\n", m.sectors, m.bad, m.weak, m.deleted,
              m.missing);
  // one letter a sector, after the track and the side
  for (const auto& t : m.tracks) {
    std::string line;
    for (const auto& s : t.sectors) {
      line += !s.id_ok ? 'I' : !s.has_data ? '-' : !s.data_ok ? 'C' : s.weak ? 'w' : s.deleted ? 'd' : '.';
    }
    std::printf("%5.1f/%d  %-32s %s%s\n", t.number, t.side, line.c_str(), t.encoding.c_str(),
                t.unusual ? "  unusual" : "");
  }
  std::printf(". good  C data check wrong  I ID check wrong  w weak  d deleted  - no data\n");
  return 0;
}

host::BytePage page_of(const std::shared_ptr<host::OpenMedium>& open, const MediaLookOptions& o,
                       const std::optional<std::string>& what) {
  if (!what) {
    return host::BytePage::of_disk(open);
  }
  if (o.block) {
    const auto n = number(*what, "a block");
    if (n == 0) {
      throw std::invalid_argument("blocks are counted from 1");
    }
    return host::BytePage::of_block(open, static_cast<std::size_t>(n - 1));
  }
  return host::BytePage::of_file(open, volume_of(*open, o.part), *what);
}

int bytes(const MediaLookOptions& o) {
  const auto open = std::make_shared<host::OpenMedium>(host::to_path(o.file));
  auto page = page_of(open, o, o.what.empty() ? std::nullopt : std::optional(o.what[0]));
  const auto from = o.at.empty() ? 0 : number(o.at, "--at");
  if (from >= page.size()) {
    throw std::runtime_error("it ends before that");
  }
  const auto count =
      std::min({o.count.empty() ? std::uint64_t{256} : number(o.count, "--count"), page.size() - from, kMostBytes});
  std::vector<std::uint8_t> all;
  for (std::uint64_t i = 0; i < count; ++i) {
    all.push_back(page.at(from + i));
  }
  if (o.json) {
    print({{"title", page.title()}, {"size", page.size()}, {"at", from}, {"bytes", all}});
    return 0;
  }
  constexpr std::size_t kWide = 16;
  for (std::size_t row = 0; row < all.size(); row += kWide) {
    const auto part = std::span(all).subspan(row, std::min(kWide, all.size() - row));
    std::string hex;
    for (const auto b : part) {
      char digits[4];
      std::snprintf(digits, sizeof digits, "%02X ", static_cast<unsigned>(b));
      hex += digits;
    }
    std::printf("%08llX  %-48s %s\n", static_cast<unsigned long long>(from + row), hex.c_str(),
                media::shown_text(part).c_str());
  }
  return 0;
}

int write_bytes(const MediaLookOptions& o) {
  if (o.what.empty() || o.what.size() > 2 || o.at.empty()) {
    throw std::invalid_argument("write-bytes needs what to write, and --at with where");
  }
  const auto open = std::make_shared<host::OpenMedium>(host::to_path(o.file));
  auto page = page_of(open, o, o.what.size() == 2 ? std::optional(o.what[0]) : std::nullopt);
  const auto at = number(o.at, "--at");
  if (at >= page.size()) {
    throw std::runtime_error("it ends before that");
  }
  const auto what = media::parse_bytes(o.what.back());
  page.go(at, false);
  page.write(what);
  page.apply();
  open->save();
  std::printf("written: %zu bytes at &%llX of %s\n", what.size(), static_cast<unsigned long long>(at),
              page.title().c_str());
  return 0;
}

int find(const MediaLookOptions& o) {
  if (o.what.size() != 1) {
    throw std::invalid_argument("find needs what to look for: text, or bytes such as \"A9 00 ?? 8D\"");
  }
  const media::SearchPattern pattern(o.what[0]);
  const auto m = host::open_image(host::to_path(o.file));
  json hits = json::array();
  std::size_t count = 0;
  const auto say = [&](const std::string& path, const media::SearchHit& hit) {
    ++count;
    if (o.json) {
      hits.push_back({{"file", path}, {"at", hit.at}, {"characters", hit.characters}});
    } else {
      std::printf("%s  &%llX%s%s\n", path.empty() ? "(disk)" : path.c_str(), static_cast<unsigned long long>(hit.at),
                  hit.characters.empty() ? "" : "  in ", std::string(hit.characters).c_str());
    }
  };
  for (const auto& hit : media::find_in_files(m, pattern, kMostHits)) {
    say(hit.path, hit.hit);
  }
  if (m.sectors != nullptr) {
    for (std::uint64_t from = 0; count < kMostHits;) {
      const auto hit = media::find_bytes(*m.sectors, pattern, from);
      if (!hit) {
        break;
      }
      say("", *hit);
      from = hit->at + pattern.size();
    }
  }
  if (o.json) {
    print(hits);
  }
  return count != 0 ? 0 : 1;
}

// A file as what it is: its listing or its text here, a picture or a sound with --to.
int view(const MediaLookOptions& o) {
  if (o.what.empty() || o.what.size() > 2) {
    throw std::invalid_argument("view needs a file on the image, and may have a way to see it");
  }
  const auto m = host::open_image(host::to_path(o.file));
  const auto part = static_cast<std::size_t>(std::max(0, o.part));
  const auto* files = part < m.volumes.size() ? m.volumes[part].files.get() : nullptr;
  const auto entry = files != nullptr ? media::find_file(*files, o.what[0]) : std::nullopt;
  if (!entry || entry->folder) {
    throw std::runtime_error("there is no file " + o.what[0] + " on it");
  }
  media::FileAbout about{entry->name, entry->kind, files->name(), std::string(m.format() != nullptr ? m.format()->machines : "")};
  const host::FileView shown(files->read(*entry).bytes, std::move(about));
  std::size_t way = 0;
  if (o.what.size() == 2) {
    const auto it = std::ranges::find(shown.ways(), o.what[1], &host::FileView::Way::name);
    if (it == shown.ways().end()) {
      std::string ways;
      for (const auto& w : shown.ways()) {
        ways += (ways.empty() ? "" : ", ") + w.name;
      }
      throw std::runtime_error("it can be seen as " + ways);
    }
    way = static_cast<std::size_t>(it - shown.ways().begin());
  }
  if (!o.to.empty()) {
    host::save_new_file(host::to_path(o.to), shown.saved(way).bytes);
  }
  if (o.json) {
    json ways = json::array();
    for (std::size_t i = 0; i < shown.ways().size(); ++i) {
      ways.push_back({{"way", shown.ways()[i].name}, {"about", shown.about(i)}});
    }
    print({{"known", shown.known()}, {"ways", std::move(ways)}, {"lines", shown.lines(way, 100'000)}});
    return 0;
  }
  std::printf("%s\n", shown.about(way).c_str());
  if (o.to.empty()) {
    for (const auto& line : shown.lines(way, 100'000)) {
      std::printf("%s\n", line.c_str());
    }
  }
  return 0;
}

int sound(const MediaLookOptions& o) {
  host::OpenMedium open(host::to_path(o.file));
  std::unique_ptr<media::TapeSound> heard;
  if (o.what.empty()) {
    heard = std::make_unique<media::TapeSound>(open.medium());
  } else {
    const auto n = number(o.what[0], "a block");
    if (open.tape() == nullptr) {
      throw std::runtime_error(open.name() + ": " + open.why_not());
    }
    if (n == 0 || n > open.tape()->size()) {
      throw std::runtime_error("there is no such block on the tape");
    }
    const auto at = static_cast<std::size_t>(n - 1);
    heard = std::make_unique<media::TapeSound>(open.tape()->piece(at).format, open.tape()->tape_of(at));
  }
  if (!o.to.empty()) {
    host::save_new_file(host::to_path(o.to), media::wav_file(heard->samples(0, heard->seconds()), heard->rate()));
  }
  if (o.json) {
    json parts = json::array();
    for (const auto& p : heard->parts()) {
      parts.push_back({{"start", p.start}, {"end", p.end}, {"name", p.name}, {"bytes", p.bytes}, {"good", p.good}});
    }
    print({{"seconds", heard->seconds()}, {"recorded", heard->recorded()}, {"parts", std::move(parts)}});
    return 0;
  }
  std::printf("%.3f seconds, %s\n", heard->seconds(), heard->recorded() ? "a recording" : "made from the image");
  for (const auto& p : heard->parts()) {
    std::printf("%9.3f %9.3f  %-24s %zu bytes%s\n", p.start, p.end, p.name.c_str(), p.bytes,
                p.good ? "" : "  WRONG CHECK");
  }
  return 0;
}

const char* name_of(media::FileCompared::Result r) {
  using Result = media::FileCompared::Result;
  return r == Result::Same        ? "same"
         : r == Result::Different ? "different"
         : r == Result::FirstOnly ? "first"
                                  : "second";
}

int compare(const MediaLookOptions& o) {
  if (o.what.empty() || o.what.size() > 3) {
    throw std::invalid_argument("compare needs two images, and may have a file on each");
  }
  const auto a = host::open_image(host::to_path(o.file)), b = host::open_image(host::to_path(o.what[0]));
  std::shared_ptr<const media::Source> one, two;
  std::vector<media::FileCompared> files;
  const auto filing = [&](const media::Medium& m) -> const media::FilingSystem* {
    for (std::size_t v = 0; v < m.volumes.size(); ++v) {
      if (m.volumes[v].files != nullptr && (o.part == 0 || v + 1 == static_cast<std::size_t>(o.part))) {
        return m.volumes[v].files.get();
      }
    }
    return nullptr;
  };
  if (o.what.size() > 1) {
    const auto file = [&](const media::Medium& m, const std::string& path) {
      const auto* on = filing(m);
      const auto entry = on != nullptr ? media::find_file(*on, path) : std::nullopt;
      if (!entry) {
        throw std::runtime_error(path + " isn't on " + m.name);
      }
      return std::make_shared<media::MemorySource>(on->read(*entry).bytes);
    };
    one = file(a, o.what[1]);
    two = file(b, o.what.back());
  } else {
    const auto whole = [](const media::Medium& m) -> std::shared_ptr<const media::Source> {
      if (m.sectors != nullptr) {
        return m.sectors;
      }
      if (m.data == nullptr) {
        throw std::runtime_error(m.name + " is too large to be compared");
      }
      return std::make_shared<media::MemorySource>(*m.data);
    };
    one = whole(a);
    two = whole(b);
    if (filing(a) != nullptr && filing(b) != nullptr) {
      files = media::compare_files(*filing(a), *filing(b));
    }
  }
  const auto d = media::compare_bytes(*one, *two);
  const bool same = d.same() && std::ranges::all_of(
                                    files, [](const auto& f) { return f.result == media::FileCompared::Result::Same; });
  if (o.json) {
    json ranges = json::array(), list = json::array();
    for (const auto& r : d.ranges) {
      ranges.push_back({{"at", r.offset}, {"length", r.length}});
    }
    for (const auto& f : files) {
      list.push_back({{"path", f.path}, {"result", name_of(f.result)}, {"about", f.about}});
    }
    print({{"same", same},
           {"different", d.different},
           {"sizes", {d.first_size, d.second_size}},
           {"ranges", std::move(ranges)},
           {"files", std::move(list)}});
    return same ? 0 : 1;
  }
  std::printf("%llu and %llu bytes, %llu of them different\n", static_cast<unsigned long long>(d.first_size),
              static_cast<unsigned long long>(d.second_size), static_cast<unsigned long long>(d.different));
  if (files.empty()) {
    for (const auto& r : d.ranges) {
      std::printf("&%llX  %llu bytes\n", static_cast<unsigned long long>(r.offset),
                  static_cast<unsigned long long>(r.length));
    }
  }
  for (const auto& f : files) {
    std::printf("%-10s %s%s%s\n", name_of(f.result), f.path.c_str(), f.about.empty() ? "" : "  ", f.about.c_str());
  }
  return same ? 0 : 1;
}

} // namespace

int look_at_media(const std::string& action, const MediaLookOptions& o) {
  if (action == "map") {
    return map(o);
  }
  if (action == "bytes") {
    return bytes(o);
  }
  if (action == "write-bytes") {
    return write_bytes(o);
  }
  if (action == "sound") {
    return sound(o);
  }
  if (action == "view") {
    return view(o);
  }
  return action == "find" ? find(o) : compare(o);
}

} // namespace vitrine::cli
