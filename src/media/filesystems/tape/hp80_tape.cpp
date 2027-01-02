// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/hti/hti_tape.h"
#include "media/filesystems/tape/tape_list.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The HP-85's cartridges, as its ROM writes them. A record is a stretch of words after a gap: zeros, a single 1, and
// then bytes that needn't begin with a word. The first four pairs of bytes are its heading: flags and the file's
// number, the record's number, the bytes used, and the sum of these three. The data follow with a sum of their own, in
// pairs as well. File 0 is the directory, two records of 21 entries of 12 bytes, and the same again as a spare.

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kRecord = 256, kHeading = 8, kEntry = 12, kEntries = 21;
constexpr unsigned kLeader = 8;         // zeros before the 1, at the least; there are fifteen or more
constexpr unsigned kMostRecords = 1024; // more than the two tracks have room for
constexpr unsigned kDirectoryRecords = 4, kSpare = 2;
constexpr std::uint8_t kLast = 0x80, kProgram = 0x20, kData = 0x10, kPurged = 0x40, kBinary = 0x08;

struct Record {
  Bytes data;
  bool whole = false; // its sum is right
};
using Records = std::map<std::pair<unsigned, unsigned>, Record>; // by the numbers of its file and its own

unsigned pair_at(std::span<const std::uint8_t> d, std::size_t at) { return unsigned{d[at]} << 8 | d[at + 1]; }
unsigned low_first(std::span<const std::uint8_t> d, std::size_t at) { return d[at] | unsigned{d[at + 1]} << 8; }

bool sum_is_right(std::span<const std::uint8_t> d, std::size_t length) {
  if (d.size() < length + 2) {
    return false;
  }
  unsigned sum = 0;
  for (std::size_t i = 0; i < length; ++i) {
    sum += (i & 1) == 0 ? unsigned{d[i]} << 8 : d[i];
  }
  return (sum & 0xFFFF) == pair_at(d, length);
}

// The bytes of a stretch of words, from after its first 1. Empty for the filling between records, which is all ones.
Bytes bytes_of(const std::vector<std::uint16_t>& words) {
  const auto bit = [&](std::size_t n) { return (words[n / 16] >> (15 - n % 16) & 1) != 0; };
  const std::size_t bits = words.size() * 16;
  std::size_t at = 0;
  while (at < bits && !bit(at)) {
    ++at;
  }
  Bytes out;
  if (at < kLeader) {
    return out;
  }
  for (++at; at + 8 <= bits; at += 8) {
    unsigned value = 0;
    for (std::size_t n = 0; n < 8; ++n) {
      value = value << 1 | (bit(at + n) ? 1 : 0);
    }
    out.push_back(static_cast<std::uint8_t>(value));
  }
  return out;
}

void keep(const std::vector<std::uint16_t>& words, Records& records) {
  const Bytes all = bytes_of(words);
  if (all.size() <= kHeading || !sum_is_right(all, kHeading - 2)) {
    return;
  }
  const auto data = std::span(all).subspan(kHeading);
  const unsigned used = all[5]; // two less than the bytes, or FF for a full record
  const std::size_t length = used == 0xFF ? kRecord : std::min<std::size_t>(used + 2u, kRecord);
  const bool whole = sum_is_right(data, length);
  const auto kept = data.first(std::min(length, data.size()));
  // what is left of an older file comes after the newer one's records
  records.try_emplace({all[1], pair_at(all, 2) & 0x0FFF}, Record{Bytes(kept.begin(), kept.end()), whole});
}

Records records_on(const devices::HtiTape& tape) {
  Records records;
  for (unsigned track = 0; track < devices::HtiTape::kTracks; ++track) {
    std::vector<std::uint16_t> run;
    devices::HtiTape::Position end = 0;
    for (std::size_t n = 0; n < tape.words(track); ++n) {
      const auto word = tape.word(track, n);
      if (word.position != end) {
        keep(run, records);
        run.clear();
      }
      run.push_back(word.bits);
      end = devices::HtiTape::word_end(word);
    }
    keep(run, records);
  }
  return records;
}

std::string kind_of(std::uint8_t type, unsigned record_bytes) { // in the words of the same files on a disk
  switch (type & (kProgram | kData | kBinary)) {
  case kProgram:
    return "HP-80 BASIC";
  case kData:
    return std::format("HP-80 data, records of {}", record_bytes);
  case kBinary:
    return "HP-80 binary";
  default:
    return std::format("type {:02X}", type);
  }
}

FileData file_of(const Records& records, unsigned number, unsigned count) {
  FileData file;
  bool missing = false;
  for (unsigned n = 0; n < count; ++n) {
    const auto found = records.find({number, n});
    if (found == records.end()) {
      missing = true;
      file.bad.push_back({file.bytes.size(), kRecord});
      file.bytes.resize(file.bytes.size() + kRecord);
      continue;
    }
    if (!found->second.whole) {
      file.bad.push_back({file.bytes.size(), found->second.data.size()});
    }
    file.bytes.insert(file.bytes.end(), found->second.data.begin(), found->second.data.end());
  }
  if (!file.bad.empty()) {
    file.problem = missing ? "parts of it aren't on the tape" : "a sum is wrong";
  }
  return file;
}

} // namespace

std::unique_ptr<TapeFiles> open_hp80_tape(std::span<const std::uint8_t> data) {
  const auto tape = devices::HtiTape::read(data);
  if (!tape) {
    return nullptr;
  }
  const Records records = records_on(*tape);
  auto files = std::make_unique<TapeFiles>("HP-85 tape");
  for (unsigned n = 0; n < kDirectoryRecords - kSpare; ++n) {
    auto found = records.find({0, n});
    if (found == records.end() || !found->second.whole) {
      const auto spare = records.find({0, n + kSpare});
      found = spare != records.end() ? spare : found;
    }
    if (found == records.end()) {
      break;
    }
    const std::span<const std::uint8_t> directory = found->second.data;
    for (std::size_t at = 0; at < kEntries * kEntry && at + kEntry <= directory.size(); at += kEntry) {
      const std::uint8_t type = directory[at + 7];
      if ((type & kLast) != 0) {
        return files;
      }
      const unsigned count = low_first(directory, at + 8);
      if ((type & kPurged) != 0 || count > kMostRecords) {
        continue;
      }
      FileEntry entry;
      entry.name = tape_text(directory.subspan(at, 6));
      entry.kind = kind_of(type, low_first(directory, at + 10));
      files->append(std::move(entry), file_of(records, directory[at + 6], count));
    }
  }
  return files;
}

} // namespace vitrine::media
