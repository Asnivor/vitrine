// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/movie/movie.h"

#include "common/version.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <charconv>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace vitrine::host {

namespace {

std::vector<std::string_view> lines(std::string_view text) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  while (start < text.size()) {
    auto end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    auto line = text.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    out.push_back(line);
    start = end + 1;
  }
  return out;
}

std::uint64_t to_u64(std::string_view s) {
  std::uint64_t v = 0;
  std::from_chars(s.data(), s.data() + s.size(), v);
  return v;
}

} // namespace

std::string Movie::header(std::string_view key) const {
  for (const auto& [k, v] : headers_) {
    if (k == key) {
      return v;
    }
  }
  return {};
}

void Movie::set_header(std::string_view key, std::string value) {
  for (auto& [k, v] : headers_) {
    if (k == key) {
      v = std::move(value);
      return;
    }
  }
  headers_.emplace_back(std::string(key), std::move(value));
}

std::uint64_t Movie::rerecords() const { return to_u64(header("rerecordCount")); }

void Movie::set_rerecords(std::uint64_t n) { set_header("rerecordCount", std::to_string(n)); }

std::string Movie::input_log_text() const {
  std::string out = "[Input]\nLogKey:" + log_key + "\n";
  for (const auto& f : frames) {
    out += f;
    out += '\n';
  }
  out += "[/Input]\n";
  return out;
}

std::optional<std::uint64_t> Movie::parse_input_log(std::string_view text, std::string& key,
                                                    std::vector<std::string>& out) {
  std::optional<std::uint64_t> frame;
  out.clear();
  for (const auto line : lines(text)) {
    if (line.starts_with("|")) {
      out.emplace_back(line);
    } else if (line.starts_with("LogKey:")) {
      key = std::string(line.substr(7));
    } else if (line.starts_with("Frame ")) {
      frame = to_u64(line.substr(6));
    }
  }
  return frame;
}

std::string Movie::media_text() const {
  // One event per line: frame, action, slot, sha1, name, path, and for select/remove the queue
  // entry - tab-separated (names may have spaces).
  static constexpr const char* kActions[] = {"insert", "eject", "add", "select", "remove", "seek", "protect"};
  std::string out;
  for (const auto& e : media) {
    out += std::to_string(e.frame) + '\t' + kActions[static_cast<int>(e.action)] + '\t' + std::to_string(e.slot) + '\t' +
           e.sha1 + '\t' + e.name + '\t' + e.path;
    if (e.action == MediaEvent::Action::Select || e.action == MediaEvent::Action::Remove ||
        e.action == MediaEvent::Action::Seek || e.action == MediaEvent::Action::WriteProtect) {
      out += '\t' + std::to_string(e.index);
    }
    out += '\n';
  }
  return out;
}

std::vector<MediaEvent> Movie::parse_media_text(std::string_view text) {
  std::vector<MediaEvent> out;
  for (const auto line : lines(text)) {
    if (line.empty()) {
      continue;
    }
    std::vector<std::string_view> f;
    std::size_t start = 0;
    while (start <= line.size()) {
      const auto at = line.find('\t', start);
      const auto end = at == std::string_view::npos ? line.size() : at;
      f.push_back(line.substr(start, end - start));
      start = end + 1;
    }
    if (f.size() < 6) {
      throw std::runtime_error("malformed Media.txt line: " + std::string(line));
    }
    MediaEvent e;
    e.frame = to_u64(f[0]);
    e.action = f[1] == "eject"    ? MediaEvent::Action::Eject
               : f[1] == "add"    ? MediaEvent::Action::Add
               : f[1] == "select" ? MediaEvent::Action::Select
               : f[1] == "remove" ? MediaEvent::Action::Remove
               : f[1] == "seek"   ? MediaEvent::Action::Seek
               : f[1] == "protect" ? MediaEvent::Action::WriteProtect
                                  : MediaEvent::Action::Insert;
    if (f.size() >= 7 && !f[6].empty()) {
      e.index = f[6] == "-1" ? -1 : static_cast<int>(to_u64(f[6]));
    }
    e.slot = static_cast<std::size_t>(to_u64(f[2]));
    e.sha1 = f[3];
    e.name = f[4];
    e.path = f[5];
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<std::byte> Movie::to_bytes() const {
  std::string header_text;
  for (const auto& [k, v] : headers_) {
    header_text += k + ' ' + v + '\n';
  }
  std::string comment_text;
  for (const auto& c : comments) {
    comment_text += c + '\n';
  }

  ZipWriter zip;
  zip.add_text("BizState 1.0", "3");
  zip.add_text("BizVersion.txt", std::string("Vitrine ") + version::full());
  zip.add_text("Header.txt", header_text);
  zip.add_text("Comments.txt", comment_text);
  zip.add_text("Subtitles.txt", "");
  zip.add_text("SyncSettings.json", sync_settings);
  zip.add_text("Input Log.txt", input_log_text());
  zip.add_text("Media.txt", media_text());
  if (!chapters.empty()) {
    zip.add_text("Chapters.txt", chapters_text(chapters));
  }
  if (anchor_state) {
    zip.add("Core.bin.zst", zstd_compress(*anchor_state, 3), false);
  }
  return zip.finish();
}

Movie Movie::from_bytes(std::span<const std::byte> data) {
  std::optional<ZipReader> zip;
  try {
    zip.emplace(data);
  } catch (const std::runtime_error&) {
    throw std::runtime_error("this is not a movie file");
  }
  const auto header = zip->read("Header.txt");
  const auto input = zip->read("Input Log.txt");
  if (!header || !input) {
    throw std::runtime_error("this is not a movie file (no header or input log)");
  }
  Movie m;
  // Named, not temporaries: lines() returns views into the text.
  const std::string header_text = to_string(*header);
  for (const auto line : lines(header_text)) {
    if (line.empty()) {
      continue;
    }
    const auto space = line.find(' ');
    const auto key = line.substr(0, space);
    if (!m.header(key).empty()) {
      continue;  // BizHawk: the first occurrence wins
    }
    m.set_header(key, space == std::string_view::npos ? std::string() : std::string(line.substr(space + 1)));
  }
  if (!m.header("MovieVersion").starts_with("Vitrine")) {
    throw std::runtime_error("this movie was not made by Vitrine (" + m.header("MovieVersion") + ")");
  }
  parse_input_log(to_string(*input), m.log_key, m.frames);
  if (const auto s = zip->read("SyncSettings.json")) {
    m.sync_settings = to_string(*s);
    while (!m.sync_settings.empty() && (m.sync_settings.back() == '\n' || m.sync_settings.back() == '\r')) {
      m.sync_settings.pop_back();
    }
  }
  if (const auto c = zip->read("Comments.txt")) {
    const std::string comment_text = to_string(*c);
    for (const auto line : lines(comment_text)) {
      if (!line.empty()) {
        m.comments.emplace_back(line);
      }
    }
  }
  if (const auto media = zip->read("Media.txt")) {
    m.media = parse_media_text(to_string(*media));
  }
  if (const auto chapters = zip->read("Chapters.txt")) {
    m.chapters = parse_chapters_text(to_string(*chapters));
  }
  if (const auto anchor = zip->read("Core.bin.zst")) {
    m.anchor_state = zstd_decompress(*anchor);
  }
  return m;
}

void Movie::save(const std::filesystem::path& path) const {
  const auto data = to_bytes();
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  auto temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out) {
      throw std::runtime_error("could not write " + temp.string());
    }
  }
  if (std::filesystem::exists(path, ec)) {
    auto backup = path;
    backup += ".bak";
    std::filesystem::rename(path, backup, ec);
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    throw std::runtime_error("could not write " + path.string() + ": " + ec.message());
  }
}

Movie Movie::load(const std::filesystem::path& path) { return from_bytes(read_file(path)); }

} // namespace vitrine::host
