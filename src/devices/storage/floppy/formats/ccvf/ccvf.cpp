// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder
// Derived from: MAME src/lib/formats/ccvf_dsk.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The levels are kept as they are in the file, not turned into flux reversals; the tracks' numbers and the labels are
//   read; anything else is an error.

#include "devices/storage/floppy/formats/ccvf/ccvf.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kSignature = "Compucolor Virtual Floppy Disk Image";
constexpr std::string_view kTrack = "Track";
constexpr std::string_view kNewLine = "\r\n";
constexpr std::size_t kBytesPerLine = 32;

// The next line, without its end; `text` is left after it.
std::string_view next_line(std::string_view& text) {
  const std::size_t end = std::min(text.find('\n'), text.size());
  std::string_view line = text.substr(0, end);
  text.remove_prefix(std::min(end + 1, text.size()));
  while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
    line.remove_suffix(1);
  }
  return line;
}

template <class Number>
Number number(std::string_view digits, int base) {
  Number value{};
  const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value, base);
  if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size()) {
    throw std::runtime_error("The Compucolor disk image has a line that isn't a track's.");
  }
  return value;
}

} // namespace

bool is_ccvf(std::span<const std::uint8_t> image) {
  return image.size() >= kSignature.size() &&
         std::equal(kSignature.begin(), kSignature.end(), image.begin(),
                    [](char expected, std::uint8_t found) { return static_cast<std::uint8_t>(expected) == found; });
}

CcvfDisk read_ccvf(std::span<const std::uint8_t> image) {
  if (!is_ccvf(image)) {
    throw std::runtime_error("Not a Compucolor disk image (.ccvf).");
  }
  CcvfDisk disk;
  std::string_view text(reinterpret_cast<const char*>(image.data()), image.size());
  bool in_track = false;
  std::size_t at = 0;
  std::size_t track_end = 0;
  while (!text.empty()) {
    std::string_view line = next_line(text);
    if (line.starts_with(kTrack)) {
      line.remove_prefix(std::min(line.find_first_of("0123456789"), line.size()));
      const auto track = number<std::size_t>(line, 10);
      if (track >= kCcvfTracks) {
        throw std::runtime_error("The Compucolor disk image has more than 41 tracks.");
      }
      in_track = true;
      at = track * kCcvfTrackBytes;
      track_end = at + kCcvfTrackBytes;
    } else if (!in_track) {
      disk.heading.append(line).append(kNewLine);
    } else {
      if (line.size() / 2 > track_end - at) {
        throw std::runtime_error("The Compucolor disk image has a track that is too long.");
      }
      for (std::size_t digit = 0; digit + 1 < line.size(); digit += 2) {
        disk.levels[at] = number<std::uint8_t>(line.substr(digit, 2), 16);
        ++at;
      }
    }
  }
  if (!in_track) {
    throw std::runtime_error("The Compucolor disk image has no tracks.");
  }
  return disk;
}

std::vector<std::uint8_t> write_ccvf(const CcvfDisk& disk) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string text = disk.heading;
  if (text.empty()) {
    text.append(kSignature).append(kNewLine);
  }
  for (std::size_t track = 0; track < kCcvfTracks; ++track) {
    text.append(kTrack).append(" ").append(std::to_string(track)).append(kNewLine);
    for (std::size_t index = 0; index < kCcvfTrackBytes; ++index) {
      const std::uint8_t value = disk.levels[track * kCcvfTrackBytes + index];
      text += kDigits[value >> 4];
      text += kDigits[value & 0x0F];
      if (index % kBytesPerLine == kBytesPerLine - 1) {
        text.append(kNewLine);
      }
    }
  }
  return {text.begin(), text.end()};
}

} // namespace vitrine::devices
