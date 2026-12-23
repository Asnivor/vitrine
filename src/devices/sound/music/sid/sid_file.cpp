// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PSID/RSID header as HVSC's SID_file_format.txt documents it (big-endian): magic, version, data offset, load,
// init and play addresses, songs, start song, speed, then three 32-byte texts; version 2 adds flags (bits 2-3 the
// clock, 4-5 the SID), the free page range and the second and third SIDs' addresses.

#include "devices/sound/music/sid/sid_file.h"

#include <algorithm>
#include <cstring>

namespace vitrine::devices::sid {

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
    // the second and third SIDs' addresses: $Dxx0 from the byte xx, which must be even and in $42-$7F or $E0-$FE
    // ($D420-$D7E0, $DE00-$DFE0); anything else means none
    const auto sid_at = [](std::uint8_t b) -> std::uint16_t {
      const bool ok = (b & 1) == 0 && ((b >= 0x42 && b <= 0x7F) || (b >= 0xE0 && b <= 0xFE));
      return ok ? static_cast<std::uint16_t>(0xD000 | (b << 4)) : std::uint16_t{0};
    };
    if (f.version >= 3) {
      f.extra_sid[0] = sid_at(image[0x7A]);
      f.extra_model[0] = (flags >> 6) & 3;
    }
    if (f.version >= 4 && f.extra_sid[0] != 0) {
      f.extra_sid[1] = sid_at(image[0x7B]);
      f.extra_model[1] = (flags >> 8) & 3;
      if (f.extra_sid[1] == f.extra_sid[0]) {
        f.extra_sid[1] = 0;
      }
    }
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

std::vector<std::uint8_t> write_psid(const SidFile& tune) {
  std::vector<std::uint8_t> d(0x7C, 0);
  const auto put16 = [&](std::size_t at, unsigned v) {
    d[at] = static_cast<std::uint8_t>(v >> 8);
    d[at + 1] = static_cast<std::uint8_t>(v);
  };
  const auto put_text = [&](std::size_t at, const std::string& s) {
    std::copy_n(s.begin(), std::min<std::size_t>(s.size(), 31), d.begin() + static_cast<std::ptrdiff_t>(at));
  };
  std::memcpy(d.data(), "PSID", 4);
  put16(4, 2);
  put16(6, 0x7C);
  put16(8, tune.load);
  put16(0x0A, tune.init);
  put16(0x0C, tune.play);
  put16(0x0E, static_cast<unsigned>(tune.songs));
  put16(0x10, static_cast<unsigned>(tune.start_song));
  put16(0x12, tune.speed >> 16);
  put16(0x14, tune.speed & 0xFFFF);
  put_text(0x16, tune.name);
  put_text(0x36, tune.author);
  put_text(0x56, tune.released);
  put16(0x76, static_cast<unsigned>((tune.clock & 3) << 2 | (tune.model & 3) << 4));
  d[0x78] = tune.free_page;
  d[0x79] = tune.free_pages;
  d.insert(d.end(), tune.data.begin(), tune.data.end());
  return d;
}

} // namespace vitrine::devices::sid
