// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PSID/RSID header as HVSC's SID_file_format.txt documents it (big-endian): magic, version, data offset, load,
// init and play addresses, songs, start song, speed, then three 32-byte texts; version 2 adds flags (bits 2-3 the
// clock, 4-5 the SID), the free page range and the second and third SIDs' addresses.

#include "cores/jukebox/sid_file.h"

#include <algorithm>
#include <cstring>

namespace vitrine::cores::sid {

namespace {

std::uint16_t be16(std::span<const std::uint8_t> d, std::size_t at) { return static_cast<std::uint16_t>(d[at] << 8 | d[at + 1]); }

std::string text(std::span<const std::uint8_t> d, std::size_t at) {
  std::string s(reinterpret_cast<const char*>(d.data() + at), 32);
  s.erase(std::find(s.begin(), s.end(), '\0'), s.end());
  // the texts are Windows-1252 / Latin-1: keep ASCII, and show the rest as '?' (the player's font is ASCII)
  for (auto& c : s) {
    if (static_cast<unsigned char>(c) >= 0x80) {
      c = '?';
    }
  }
  return s;
}

} // namespace

bool looks_like_sid(std::span<const std::uint8_t> image) {
  return image.size() >= 0x7C && (std::memcmp(image.data(), "PSID", 4) == 0 || std::memcmp(image.data(), "RSID", 4) == 0);
}

std::optional<SidFile> parse_sid(std::span<const std::uint8_t> image, std::string* error) {
  const auto fail = [&](const char* why) -> std::optional<SidFile> {
    if (error != nullptr) {
      *error = why;
    }
    return std::nullopt;
  };
  if (!looks_like_sid(image)) {
    return fail("not a SID file (no PSID or RSID header)");
  }
  SidFile f;
  f.rsid = image[0] == 'R';
  f.version = be16(image, 4);
  const std::size_t offset = be16(image, 6);
  f.load = be16(image, 8);
  f.init = be16(image, 0x0A);
  f.play = be16(image, 0x0C);
  f.songs = std::max<int>(1, be16(image, 0x0E));
  f.start_song = std::clamp<int>(be16(image, 0x10), 1, f.songs);
  f.speed = static_cast<std::uint32_t>(image[0x12]) << 24 | static_cast<std::uint32_t>(image[0x13]) << 16 |
            static_cast<std::uint32_t>(image[0x14]) << 8 | image[0x15];
  f.name = text(image, 0x16);
  f.author = text(image, 0x36);
  f.released = text(image, 0x56);
  if (f.version >= 2 && image.size() >= 0x7C) {
    const std::uint16_t flags = be16(image, 0x76);
    if ((flags & 1) != 0) {
      return fail("a Compute! Sidplayer (MUS) tune: not played yet");
    }
    f.clock = (flags >> 2) & 3;
    f.model = (flags >> 4) & 3;
    f.free_page = image[0x78];
    f.free_pages = image[0x79];
  }
  if (offset >= image.size()) {
    return fail("the SID file's data lies past its end");
  }
  auto data = image.subspan(offset);
  if (f.load == 0) {
    // the load address is the data's first two bytes, as a PRG's
    if (data.size() < 3) {
      return fail("the SID file has no data");
    }
    f.load = static_cast<std::uint16_t>(data[0] | data[1] << 8);
    data = data.subspan(2);
  }
  if (f.load + data.size() > 0x10000) {
    return fail("the SID file's data runs past the end of memory");
  }
  if (f.init == 0) {
    f.init = f.load;
  }
  f.data.assign(data.begin(), data.end());
  return f;
}

} // namespace vitrine::cores::sid
