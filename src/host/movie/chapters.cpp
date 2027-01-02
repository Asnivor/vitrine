// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/movie/chapters.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <utility>

namespace vitrine::host {

namespace {

constexpr std::uint64_t kMsPerSecond = 1000;

std::optional<std::uint64_t> number(std::string_view text) {
  std::uint64_t value = 0;
  const auto [at, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return !text.empty() && error == std::errc{} && at == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

std::uint64_t to_ms(std::uint64_t frames, Rational rate) {
  return rate.num > 0 ? frames * kMsPerSecond * rate.den / rate.num : 0;
}

} // namespace

std::string chapters_text(std::span<const Chapter> chapters) {
  std::string out;
  for (const auto& chapter : chapters) {
    out += std::to_string(chapter.frame) + '\t' + chapter.title + '\n';
  }
  return out;
}

std::vector<Chapter> parse_chapters_text(std::string_view text) {
  std::vector<Chapter> out;
  while (!text.empty()) {
    const auto end = std::min(text.find('\n'), text.size());
    auto line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    const auto tab = std::min(line.find('\t'), line.size());
    if (const auto frame = number(line.substr(0, tab))) { // (a line that is none is passed over)
      add_chapter(out, *frame, std::string(line.substr(std::min(tab + 1, line.size()))));
    }
  }
  return out;
}

std::size_t add_chapter(std::vector<Chapter>& chapters, std::uint64_t frame, std::string title) {
  std::ranges::replace_if(title, [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
  auto place = std::ranges::lower_bound(chapters, frame, {}, &Chapter::frame);
  if (title.find_first_not_of(' ') == std::string::npos) {
    title = std::format("Chapter {}", chapters.size() + 1);
  }
  if (place != chapters.end() && place->frame == frame) {
    place->title = std::move(title);
  } else {
    place = chapters.insert(place, {frame, std::move(title)});
  }
  return static_cast<std::size_t>(std::distance(chapters.begin(), place));
}

std::vector<VideoChapter> video_chapters(std::span<const Chapter> chapters, std::uint64_t from, std::uint64_t to,
                                         Rational rate) {
  std::vector<VideoChapter> out;
  if (chapters.empty() || to <= from) {
    return out;
  }
  out.push_back({0, 0, "Start"});
  for (const auto& chapter : chapters) {
    if (chapter.frame >= to) {
      break;
    }
    if (chapter.frame <= from) {
      out.front().title = chapter.title;
    } else {
      const auto start = to_ms(chapter.frame - from, rate);
      out.back().end_ms = start;
      out.push_back({start, 0, chapter.title});
    }
  }
  out.back().end_ms = to_ms(to - from, rate);
  return out;
}

std::string ffmpeg_metadata(std::span<const VideoChapter> chapters, std::uint64_t skip_ms) {
  std::string out = ";FFMETADATA1\n";
  for (const auto& chapter : chapters) {
    if (chapter.end_ms <= skip_ms) {
      continue;
    }
    out += std::format("[CHAPTER]\nTIMEBASE=1/1000\nSTART={}\nEND={}\ntitle=",
                       std::max(chapter.start_ms, skip_ms) - skip_ms, chapter.end_ms - skip_ms);
    for (const char c : chapter.title) {
      if (c == '=' || c == ';' || c == '#' || c == '\\') {
        out += '\\';
      }
      out += c;
    }
    out += '\n';
  }
  return out;
}

std::string chapter_time(std::uint64_t ms) {
  const auto s = ms / kMsPerSecond;
  return s >= 3600 ? std::format("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60)
                   : std::format("{}:{:02}", s / 60, s % 60);
}

std::string chapter_list(std::span<const VideoChapter> chapters) {
  std::string out;
  for (const auto& chapter : chapters) {
    out += chapter_time(chapter.start_ms) + " " + chapter.title + "\n";
  }
  return out;
}

void save_chapter_list(const std::filesystem::path& video, std::span<const VideoChapter> chapters) {
  if (!chapters.empty()) {
    auto path = video;
    path.replace_extension(".chapters.txt");
    std::ofstream(path, std::ios::binary | std::ios::trunc) << chapter_list(chapters);
  }
}

std::optional<std::uint64_t> chapter_frame(std::string_view text, Rational rate) {
  if (text.find(':') == std::string_view::npos) {
    return number(text);
  }
  constexpr int kMostParts = 3;
  std::uint64_t seconds = 0;
  int parts = 0;
  while (true) {
    const auto end = std::min(text.find(':'), text.size());
    const auto part = number(text.substr(0, end));
    if (!part || ++parts > kMostParts || (parts > 1 && *part >= 60) || rate.den == 0) {
      return std::nullopt;
    }
    seconds = seconds * 60 + *part;
    if (end == text.size()) {
      break;
    }
    text.remove_prefix(end + 1);
  }
  return (seconds * rate.num + rate.den - 1) / rate.den;
}

} // namespace vitrine::host
