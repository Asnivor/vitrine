// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/lib/formats/ccvf_dsk.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The levels are kept as they are in the file, not turned into flux reversals; the tracks' numbers and the labels are
//   read; anything else is an error.

#include "devices/storage/floppy/formats/ccvf/ccvf.h"

#include "devices/storage/floppy/media/flux_disk.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <utility>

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

// ---- the File Control System's sectors

constexpr std::uint8_t kSectorMark = 0x55; // then the track, the sector and their check
constexpr std::uint8_t kDataMark = 0x5A;   // then the bytes and their check
constexpr int kGapBytes = 16;              // the most between the two; FCS leaves two or three
constexpr std::size_t kCharacterBits = 10;

// Characters out of one track's signal: a start bit, eight bits from the lowest up, a stop bit.
class Characters {
public:
  Characters(std::span<const std::uint8_t> track, std::size_t bit) : track_(track), bit_(bit) {}

  // The next one; nothing where the signal is none.
  std::optional<std::uint8_t> next() {
    std::size_t idle = 0;
    while (level(bit_)) {
      ++bit_;
      if (++idle == kCcvfTrackBits) {
        return std::nullopt;
      }
    }
    int value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
      value |= level(bit_ + 1 + index) ? 1 << index : 0;
    }
    if (!level(bit_ + kCharacterBits - 1)) {
      return std::nullopt;
    }
    bit_ += kCharacterBits;
    return static_cast<std::uint8_t>(value);
  }
  // As many as `out` holds, with the two of a check after them. False if they aren't there or the check is wrong.
  bool next_checked(std::uint8_t mark, std::span<std::uint8_t> out) {
    std::uint16_t crc = crc16::update(crc16::kInit, mark);
    for (std::uint8_t& byte : out) {
      const auto character = next();
      if (!character) {
        return false;
      }
      byte = *character;
      crc = crc16::update(crc, byte);
    }
    const auto high = next();
    const auto low = next();
    return high && low && ((*high << 8) | *low) == crc;
  }
  [[nodiscard]] bool level(std::size_t bit) const {
    bit %= kCcvfTrackBits;
    return ((track_[bit / 8] >> (bit % 8)) & 1) != 0;
  }

private:
  std::span<const std::uint8_t> track_;
  std::size_t bit_;
};

// Finds the data that follows a sector's heading.
bool read_fcs_data(Characters& characters, std::span<std::uint8_t> out) {
  for (int gap = 0; gap < kGapBytes; ++gap) {
    const auto character = characters.next();
    if (!character) {
      return false;
    }
    if (*character == kDataMark) {
      return characters.next_checked(kDataMark, out);
    }
  }
  return false;
}

std::string trimmed(std::span<const std::uint8_t> name) {
  std::string text;
  for (const std::uint8_t byte : name) {
    text += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : '?';
  }
  text.resize(text.find_last_not_of(' ') + 1);
  return text;
}

} // namespace

FcsSectors read_fcs_sectors(const CcvfDisk& disk) {
  FcsSectors sectors;
  for (std::size_t track = 1; track < kCcvfTracks; ++track) {
    const auto signal = std::span(disk.levels).subspan(track * kCcvfTrackBytes, kCcvfTrackBytes);
    for (std::size_t bit = 0; bit < kCcvfTrackBits; ++bit) {
      Characters characters(signal, bit);
      if (characters.level(bit) || characters.next() != kSectorMark) {
        continue;
      }
      std::array<std::uint8_t, 2> heading{}; // the track and the sector
      if (!characters.next_checked(kSectorMark, heading) || heading[0] != track || heading[1] >= kFcsSectorsPerTrack) {
        continue;
      }
      const std::size_t block = (track - 1) * kFcsSectorsPerTrack + heading[1];
      std::array<std::uint8_t, kFcsSectorBytes> data{};
      if (!sectors.good[block] && read_fcs_data(characters, data)) {
        std::ranges::copy(data, sectors.bytes.begin() + static_cast<std::ptrdiff_t>(block * kFcsSectorBytes));
        sectors.good[block] = true;
      }
    }
  }
  return sectors;
}

std::optional<FcsDirectory> read_fcs_directory(const FcsSectors& sectors) {
  // A block of the directory: its number, the last one's number, and six entries.
  constexpr std::size_t kEntries = 6;
  constexpr std::size_t kEntryBytes = 21;
  constexpr std::uint8_t kVolume = 0x41;
  constexpr std::uint8_t kFree = 0x01; // the space after the last file, and the directory's end
  constexpr std::uint8_t kFile = 0x03;
  constexpr std::size_t kLongestDirectory = 100;
  const auto block = [&](std::size_t number) {
    return std::span(sectors.bytes).subspan(number * kFcsSectorBytes, kFcsSectorBytes);
  };
  const std::size_t last = block(0)[1];
  if (!sectors.good[0] || block(0)[0] != 0 || block(0)[2] != kVolume || last >= kLongestDirectory) {
    return std::nullopt;
  }
  FcsDirectory directory;
  directory.volume = trimmed(block(0).subspan(3, 10));
  for (std::size_t number = 0; number <= last; ++number) {
    for (std::size_t index = 0; index < kEntries; ++index) {
      const auto entry = block(number).subspan(2 + index * kEntryBytes, kEntryBytes);
      if (entry[0] == kFree || !sectors.good[number]) {
        return directory;
      }
      if (entry[0] != kFile) {
        continue;
      }
      const auto word = [&](std::size_t at) { return entry[at] | (entry[at + 1] << 8); };
      FcsFile file;
      file.name = trimmed(entry.subspan(1, 6)) + "." + trimmed(entry.subspan(7, 3)) + ";" + std::to_string(entry[10]);
      file.first_block = static_cast<std::size_t>(word(11));
      file.blocks = static_cast<std::size_t>(word(13));
      file.bytes = file.blocks == 0 ? 0 : (file.blocks - 1) * kFcsSectorBytes + entry[15];
      file.load_address = static_cast<std::uint16_t>(word(16));
      if (file.first_block + file.blocks <= kFcsBlocks) {
        directory.files.push_back(std::move(file));
      }
    }
  }
  return directory;
}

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
