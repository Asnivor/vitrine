// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/larken/larken.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

// The directory track as the ROM lays it out in the &3040 buffer (FORMAT at &3BC2): its 24-byte
// header, then the 80-byte track map at &3058 and the 52 36-byte name cells at &30A8.
constexpr int kHeaderBytes = 24;
constexpr int kTrackMapBytes = 80;
constexpr int kCellBytes = 36;
constexpr int kCells = 52;
constexpr int kCellNameBytes = 9;
constexpr int kCellTracksOffset = 11;
constexpr int kCellTracks = 24;
constexpr std::uint8_t kCellStart = 0xFF;
constexpr std::uint8_t kCellDeleted = 0xFE;
constexpr std::uint8_t kCellNameEnd = 0xFD;
constexpr std::uint8_t kCellTracksEnd = 0xF9;
constexpr std::uint8_t kDirectoryEnd = 0xFA;
constexpr std::uint8_t kUsedTrack = 0x80;
constexpr int kHeaderTrack = 1;
constexpr int kHeaderLength = 14;

// LDOS stores names in the ZX81 character set: the ROM prints them with RST 10 after clearing
// bit 6 (&3A99), and the codes below are the ZX81 font's 64 characters.
std::string decode_name(std::span<const std::uint8_t> bytes) {
  // Codes 0x00-0x1B: the space, ten graphics, then the punctuation the font draws there.
  static constexpr std::string_view kCharacters[] = {
      " ", "▘", "▝", "▀", "▖", "▌", "▞", "▛", "▚", "▙", "▟", "\"", "£", "$",
      ":", "?", "(", ")", ">", "<", "=", "+", "-", "*", "/", ";",  ",", ".",
  };
  std::string out;
  for (const auto byte : bytes) {
    const auto code = byte & 0x3F; // bit 7 is inverse and bit 6 the display-file HALT flag
    if (code == 0) {
      continue;
    }
    if (code < static_cast<std::uint8_t>(std::size(kCharacters))) {
      out += kCharacters[code];
    } else if (code >= 0x1C && code <= 0x25) {
      out.push_back(static_cast<char>('0' + (code - 0x1C)));
    } else {
      out.push_back(static_cast<char>('A' + (code - 0x26)));
    }
  }
  return out;
}

} // namespace

bool is_larken_image(std::span<const std::uint8_t> image) {
  return image.size() == static_cast<std::size_t>(kLarkenImageBytes);
}

std::vector<std::uint8_t> blank_larken_image() { return std::vector<std::uint8_t>(kLarkenImageBytes, 0); }

LarkenDirectory read_larken_directory(std::span<const std::uint8_t> image) {
  LarkenDirectory directory;
  if (!is_larken_image(image)) {
    return directory;
  }
  const auto track0 = image.first(kLarkenTrackBytes);
  for (int track = 1; track < kLarkenTracks; ++track) {
    if ((track0[kHeaderBytes + track] & kUsedTrack) == 0) {
      ++directory.free_tracks;
    }
  }
  for (int index = 0; index < kCells; ++index) {
    const int offset = kHeaderBytes + kTrackMapBytes + index * kCellBytes;
    if (track0[offset] != kCellStart || track0[offset + 1] == kCellDeleted) {
      continue;
    }
    if (track0[offset + 10] != kCellNameEnd) {
      continue;
    }
    LarkenFile file;
    file.name = decode_name(track0.subspan(offset + 1, kCellNameBytes));
    int blocks = 0;
    for (int i = 0; i < kCellTracks; ++i) {
      const auto byte = track0[offset + kCellTracksOffset + i];
      if (byte == kCellTracksEnd) {
        break;
      }
      ++blocks;
      if ((byte & kUsedTrack) == 0) {
        continue;
      }
      const int track = byte & 0x7F;
      if (track >= 1 && track < kLarkenTracks) {
        file.tracks.push_back(track);
      }
    }
    file.blocks = blocks;
    bool headers = !file.tracks.empty();
    for (const int track : file.tracks) {
      const auto header = image.subspan(track * kLarkenTrackBytes, kHeaderBytes);
      if (header[0] != kCellStart || (header[kHeaderTrack] & 0x7F) != track) {
        headers = false;
        break;
      }
      file.size += header[kHeaderLength] | (header[kHeaderLength + 1] << 8);
    }
    if (!headers) {
      file.size = file.blocks * 1960;
    }
    directory.files.push_back(std::move(file));
  }
  return directory;
}

} // namespace vitrine::devices
