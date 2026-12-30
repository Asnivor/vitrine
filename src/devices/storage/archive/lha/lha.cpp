// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/archive/lha/lha.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <lhasa.h>
#include <memory>

namespace vitrine::devices {

namespace {

constexpr std::size_t kMostUnpacked = 512u << 20; // a damaged or malicious header may promise anything
constexpr std::size_t kPiece = 64u << 10;

struct MemoryStream {
  std::span<const std::uint8_t> data;
  std::size_t at = 0;
};

int stream_read(void* handle, void* buf, size_t len) {
  auto& s = *static_cast<MemoryStream*>(handle);
  if (s.at >= s.data.size()) {
    return 0;
  }
  const std::size_t n = std::min(len, s.data.size() - s.at);
  std::memcpy(buf, s.data.data() + s.at, n);
  s.at += n;
  return static_cast<int>(n);
}

int stream_skip(void* handle, size_t len) {
  auto& s = *static_cast<MemoryStream*>(handle);
  if (s.at >= s.data.size() || len > s.data.size() - s.at) {
    return 0;
  }
  s.at += len;
  return 1;
}

void stream_close(void*) {}

// CRC-16/ARC, which LHA keeps of each file as it was before packing.
std::uint16_t sum_of(std::span<const std::uint8_t> data) {
  std::uint16_t crc = 0;
  for (const auto b : data) {
    crc ^= b;
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 1) != 0 ? crc >> 1 ^ 0xA001 : crc >> 1);
    }
  }
  return crc;
}

// The time at byte 15 of a header: MS-DOS's in the first two kinds, seconds since 1970 in the later ones.
std::string date_of(const LHAFileHeader& header) {
  if (header.raw_data == nullptr || header.raw_data_len < 19) {
    return {};
  }
  const auto* t = header.raw_data + 15;
  const std::uint32_t time = t[0] | std::uint32_t{t[1]} << 8 | std::uint32_t{t[2]} << 16 | std::uint32_t{t[3]} << 24;
  if (time == 0) {
    return {};
  }
  if (header.header_level >= 2) {
    // days to a date of the Gregorian calendar, counted from 1 March of the year 0
    const std::uint32_t days = time / 86400 + 719468;
    const std::uint32_t era = days / 146097;
    const std::uint32_t of_era = days % 146097;
    const std::uint32_t year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    const std::uint32_t of_year = of_era - (365 * year + year / 4 - year / 100);
    const std::uint32_t m = (5 * of_year + 2) / 153;
    const std::uint32_t month = m < 10 ? m + 3 : m - 9;
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", year + era * 400 + (month <= 2 ? 1 : 0), month,
                       of_year - (153 * m + 2) / 5 + 1, time / 3600 % 24, time / 60 % 60, time % 60);
  }
  const auto month = time >> 21 & 15, day = time >> 16 & 31;
  const auto hour = time >> 11 & 31, minute = time >> 5 & 63, second = (time & 31) * 2;
  if (month < 1 || month > 12 || day < 1 || hour > 23 || minute > 59 || second > 59) {
    return {};
  }
  return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", 1980 + (time >> 25), month, day, hour, minute, second);
}

} // namespace

bool is_lha(std::span<const std::uint8_t> data) {
  return data.size() >= 21 && data[2] == '-' && data[6] == '-' &&
         ((data[3] == 'l' && (data[4] == 'h' || data[4] == 'z')) || (data[3] == 'p' && data[4] == 'm'));
}

std::string archive_path(std::string_view raw) {
  std::string path(raw);
  std::ranges::replace(path, '\\', '/');
  std::string out;
  std::size_t start = 0;
  while (start <= path.size()) {
    const std::size_t end = std::min(path.find('/', start), path.size());
    const std::string_view part = std::string_view(path).substr(start, end - start);
    if (!part.empty() && part != "." && part != "..") {
      if (!out.empty()) {
        out += '/';
      }
      out += part;
    }
    start = end + 1;
  }
  return out;
}

std::vector<LhaEntry> read_lha(std::span<const std::uint8_t> data) {
  MemoryStream memory{data};
  static const LHAInputStreamType kType{stream_read, stream_skip, stream_close};
  const std::unique_ptr<LHAInputStream, decltype(&lha_input_stream_free)> stream(lha_input_stream_new(&kType, &memory),
                                                                                 &lha_input_stream_free);
  if (stream == nullptr) {
    return {};
  }
  const std::unique_ptr<LHAReader, decltype(&lha_reader_free)> reader(lha_reader_new(stream.get()), &lha_reader_free);
  if (reader == nullptr) {
    return {};
  }
  std::vector<LhaEntry> entries;
  std::size_t unpacked = 0;
  while (const LHAFileHeader* header = lha_reader_next_file(reader.get())) {
    LhaEntry entry;
    entry.date = date_of(*header);
    entry.directory = std::strcmp(header->compress_method, LHA_COMPRESS_TYPE_DIR) == 0;
    if (header->filename == nullptr && !entry.directory) {
      continue;
    }
    std::string path = header->path != nullptr ? std::string(header->path) : std::string();
    if (header->filename != nullptr) {
      path += std::string("/") + header->filename;
    }
    entry.path = archive_path(path);
    if (!entry.directory) {
      const std::size_t length = header->length;
      const std::size_t body = memory.at; // the header has been read, and nothing after it
      while (entry.data.size() < length) {
        const std::size_t before = entry.data.size();
        const std::size_t piece = std::min({length - before, kPiece, kMostUnpacked - unpacked});
        if (piece == 0) {
          break;
        }
        entry.data.resize(before + piece);
        const std::size_t got = lha_reader_read(reader.get(), entry.data.data() + before, piece);
        entry.data.resize(before + got);
        unpacked += got;
        if (got == 0) {
          break;
        }
      }
      const std::string_view method(header->compress_method);
      if (entry.data.size() < length && (method == "-lh0-" || method == "-lz4-" || method == "-pm0-")) {
        // the library gives a stored file in whole pieces only: the start of the one that the archive ends in
        const auto rest = data.subspan(std::min(body + entry.data.size(), data.size()));
        const auto count = std::min({rest.size(), length - entry.data.size(), kMostUnpacked - unpacked});
        entry.data.insert(entry.data.end(), rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(count));
        unpacked += count;
      }
      entry.cut_short = entry.data.size() != length;
      entry.bad_sum = !entry.cut_short && sum_of(entry.data) != header->crc;
    }
    if (!entry.path.empty() || entry.cut_short) {
      entries.push_back(std::move(entry));
    }
  }
  return entries;
}

} // namespace vitrine::devices
