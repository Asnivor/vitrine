// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/file_sums.h"

#include "common/archive_reader.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <system_error>

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] fs::path to_path(std::string_view text) { return fs::path(std::u8string(text.begin(), text.end())); }
[[nodiscard]] std::string utf8(const fs::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

// The files that a cue sheet names, beside it: FILE "track 1.bin" BINARY.
[[nodiscard]] std::vector<fs::path> files_of_cue(const fs::path& cue) {
  std::vector<fs::path> files;
  std::ifstream in(cue);
  std::string line;
  while (std::getline(in, line)) {
    const auto start = line.find_first_not_of(" \t");
    const auto from = line.find('"');
    const auto to = line.rfind('"');
    if (start == std::string::npos || line.compare(start, 5, "FILE ") != 0 || from == to) {
      continue;
    }
    fs::path file = cue.parent_path() / to_path(std::string_view(line).substr(from + 1, to - from - 1)).filename();
    std::error_code error;
    if (fs::is_regular_file(file, error) && std::ranges::find(files, file) == files.end()) {
      files.push_back(std::move(file));
    }
  }
  return files;
}

[[nodiscard]] std::vector<FileSums> sums_in_archive(const fs::path& path, std::string_view wanted) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("Can't read " + utf8(path.filename()));
  }
  std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
  const ArchiveReader archive(std::as_bytes(std::span(bytes)), utf8(path.filename()));
  std::vector<FileSums> out;
  auto names = archive.names();
  std::ranges::sort(names);
  for (const auto& name : names) {
    if (name.ends_with('/') || (!wanted.empty() && name != wanted)) {
      continue;
    }
    if (const auto data = archive.read(name)) {
      out.push_back({name, data->size(), checksums(*data)});
    }
  }
  return out;
}

} // namespace

std::vector<FileSums> file_sums(std::string_view path,
                                const std::function<bool(std::uint64_t done, std::uint64_t all)>& tell) {
  const auto bar = path.find('|');
  const fs::path file = to_path(path.substr(0, bar));
  const std::string_view entry = bar == std::string_view::npos ? std::string_view{} : path.substr(bar + 1);
  const bool whole = entry.empty() || entry == "*" || entry == "+"; // the last two: a medium made of several files
  if (is_archive(file)) {
    auto sums = sums_in_archive(file, whole ? std::string_view{} : entry);
    if (!sums.empty()) {
      return sums;
    }
    if (const auto data = whole ? std::nullopt : read_media_path(path)) { // an archive in an archive, or one of a D88's
      return {{std::string(entry.substr(entry.rfind('|') + 1)), data->size(), checksums(std::as_bytes(std::span(*data)))}};
    }
    throw std::runtime_error("Nothing to read in " + utf8(file.filename()));
  }
  std::vector<fs::path> files{file};
  auto extension = utf8(file.extension());
  if (extension == ".cue" || extension == ".CUE" || extension == ".Cue") {
    std::ranges::copy(files_of_cue(file), std::back_inserter(files));
  }
  std::uint64_t all = 0;
  for (const auto& one : files) {
    std::error_code error;
    const auto size = fs::file_size(one, error);
    all += error ? 0 : size;
  }
  constexpr std::size_t kPart = std::size_t{1} << 20;
  std::vector<char> part(kPart);
  std::uint64_t done = 0;
  std::vector<FileSums> out;
  for (const auto& one : files) {
    std::ifstream in(one, std::ios::binary);
    if (!in) {
      throw std::runtime_error("Can't read " + utf8(one.filename()));
    }
    ChecksumMaker maker;
    std::uint64_t size = 0;
    while (in) {
      in.read(part.data(), static_cast<std::streamsize>(part.size()));
      const auto got = static_cast<std::size_t>(in.gcount());
      maker.add(std::as_bytes(std::span(part).first(got)));
      size += got;
      done += got;
      if (tell && !tell(done, all)) {
        return {};
      }
    }
    if (in.bad()) {
      throw std::runtime_error("Can't read all of " + utf8(one.filename()));
    }
    out.push_back({utf8(one.filename()), size, maker.finish()});
  }
  return out;
}

std::vector<std::pair<std::string, std::string>> named_sums(const Checksums& sums) {
  return {{"CRC32", sums.crc32}, {"MD5", sums.md5}, {"SHA-1", sums.sha1}, {"SHA-256", sums.sha256}};
}

} // namespace vitrine::host
