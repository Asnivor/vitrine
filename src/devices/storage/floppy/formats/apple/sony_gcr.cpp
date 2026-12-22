// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apple/sony_gcr.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

namespace vitrine::devices::apple_disk {

namespace {

constexpr unsigned kTagSize = 12;
constexpr unsigned kPayload = kTagSize + kSonySectorSize;
constexpr unsigned kGroups = (kPayload + 2) / 3; // three bytes make four codes; the last group has only two
constexpr unsigned kDataCodes = kGroups * 4 - 1;
constexpr unsigned kChecksumCodes = 4;

constexpr std::array<std::uint8_t, 64> kCodes{
    0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB2, 0xB3,
    0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xCB, 0xCD, 0xCE, 0xCF, 0xD3,
    0xD6, 0xD7, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE5, 0xE6, 0xE7, 0xE9, 0xEA, 0xEB, 0xEC,
    0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF,
};
constexpr std::uint8_t kInvalid = 0xFF;
constexpr auto kValues = [] {
  std::array<std::uint8_t, 256> values{};
  values.fill(kInvalid);
  for (std::size_t value = 0; value < kCodes.size(); ++value) {
    values[kCodes[value]] = static_cast<std::uint8_t>(value);
  }
  return values;
}();

// The three running checksums, each fed by the carry of the one before, which also scramble the data they cover.
struct Checksum {
  unsigned a = 0, b = 0, c = 0;

  void rotate() {
    a = (a << 1) | (a >> 7);
    carry = (a >> 8) & 1;
    a &= 0xFF;
  }
  static void add(unsigned& sum, unsigned value, unsigned& carry) {
    sum += value + carry;
    carry = sum >> 8;
    sum &= 0xFF;
  }
  unsigned carry = 0;
};

class Writer {
public:
  void bits(unsigned value, unsigned count) {
    for (unsigned bit = count; bit > 0; --bit) {
      if ((track.cells & 7) == 0) {
        track.bytes.push_back(0);
      }
      track.set(track.cells++, ((value >> (bit - 1)) & 1) != 0);
    }
  }
  void bytes(std::initializer_list<unsigned> values) {
    for (const unsigned value : values) {
      bits(value, 8);
    }
  }
  void codes(std::initializer_list<unsigned> values) {
    for (const unsigned value : values) {
      bits(kCodes[value & 0x3F], 8);
    }
  }
  void sync(unsigned count) {
    for (unsigned number = 0; number < count; ++number) {
      bits(0x3FC, 10);
    }
  }
  // Fills up to `cells` with sync, which must be the last thing before an address mark.
  void sync_to(std::uint32_t cells) {
    while (track.cells + 10 <= cells) {
      sync(1);
    }
  }
  void data(std::span<const std::uint8_t> payload) {
    Checksum sum;
    for (unsigned group = 0; group < kGroups; ++group) {
      const std::size_t at = static_cast<std::size_t>(group) * 3;
      sum.rotate();
      const unsigned first = payload[at] ^ sum.a;
      Checksum::add(sum.c, payload[at], sum.carry);
      const unsigned second = payload[at + 1] ^ sum.c;
      Checksum::add(sum.b, payload[at + 1], sum.carry);
      const bool whole = at + 2 < payload.size();
      unsigned third = 0;
      if (whole) {
        third = payload[at + 2] ^ sum.b;
        Checksum::add(sum.a, payload[at + 2], sum.carry);
      }
      codes({((first & 0xC0) >> 2) | ((second & 0xC0) >> 4) | ((third & 0xC0) >> 6), first, second});
      if (whole) {
        codes({third});
      }
    }
    codes({((sum.a & 0xC0) >> 6) | ((sum.b & 0xC0) >> 4) | ((sum.c & 0xC0) >> 2), sum.c, sum.b, sum.a});
  }
  Track track;
};

// The revolutions a minute of each zone, whose 2 us cells then fill the track.
constexpr std::array<unsigned, 5> kZoneSpeeds{394, 429, 472, 525, 590};

// The track as disk bytes: each starts at the first one after the last byte's end. Twice round, so that a sector across
// the index is whole somewhere.
std::vector<std::uint8_t> disk_bytes(const Track& track) {
  std::vector<std::uint8_t> bytes;
  bytes.reserve(track.cells / 4);
  unsigned shift = 0;
  for (std::uint32_t cell = 0; cell < track.cells * 2; ++cell) {
    shift = (shift << 1) | (track.bit(cell % track.cells) ? 1u : 0u);
    if ((shift & 0x80) != 0) {
      bytes.push_back(static_cast<std::uint8_t>(shift));
      shift = 0;
    }
  }
  return bytes;
}

// `codes` starts after the data field's sector number. False if a code or the checksum is wrong.
bool decode_sector(std::span<const std::uint8_t> codes, std::span<std::uint8_t> sector) {
  std::array<std::uint8_t, kPayload> payload{};
  const auto value = [&](std::size_t at) { return static_cast<unsigned>(kValues[codes[at]]); };
  for (std::size_t at = 0; at < kDataCodes + kChecksumCodes; ++at) {
    if (value(at) == kInvalid) {
      return false;
    }
  }
  Checksum sum;
  std::size_t at = 0;
  for (unsigned group = 0; group < kGroups; ++group) {
    const std::size_t to = static_cast<std::size_t>(group) * 3;
    const unsigned high = value(at++);
    sum.rotate();
    payload[to] = static_cast<std::uint8_t>((value(at++) | ((high << 2) & 0xC0)) ^ sum.a);
    Checksum::add(sum.c, payload[to], sum.carry);
    payload[to + 1] = static_cast<std::uint8_t>((value(at++) | ((high << 4) & 0xC0)) ^ sum.c);
    Checksum::add(sum.b, payload[to + 1], sum.carry);
    if (to + 2 < payload.size()) {
      payload[to + 2] = static_cast<std::uint8_t>((value(at++) | ((high << 6) & 0xC0)) ^ sum.b);
      Checksum::add(sum.a, payload[to + 2], sum.carry);
    }
  }
  const unsigned high = value(at);
  const bool intact = (value(at + 1) | ((high << 2) & 0xC0)) == sum.c && (value(at + 2) | ((high << 4) & 0xC0)) == sum.b &&
                      (value(at + 3) | ((high << 6) & 0xC0)) == sum.a;
  if (intact) {
    std::copy(payload.begin() + kTagSize, payload.end(), sector.begin());
  }
  return intact;
}

} // namespace

unsigned sony_first_block(unsigned cylinder, unsigned side, unsigned sides) {
  unsigned block = 0;
  for (unsigned before = 0; before < cylinder; ++before) {
    block += sony_sectors(before) * sides;
  }
  return block + side * sony_sectors(cylinder);
}

Track encode_sony_track(std::span<const std::uint8_t> sectors, unsigned cylinder, unsigned side, unsigned sides) {
  const unsigned count = sony_sectors(cylinder);
  const std::uint32_t cells = 30'000'000 / kZoneSpeeds[cylinder / 16];
  // Two to one interleave, the Macintosh's and GS/OS's.
  std::array<unsigned, 12> order{};
  std::array<bool, 12> used{};
  unsigned position = 0;
  for (unsigned sector = 0; sector < count; ++sector) {
    while (used[position]) {
      position = (position + 1) % count;
    }
    used[position] = true;
    order[position] = sector;
    position = (position + 2) % count;
  }
  Writer writer;
  for (unsigned slot = 0; slot < count; ++slot) {
    const unsigned sector = order[slot];
    const unsigned track_low = cylinder & 0x3F;
    const unsigned track_high = (side << 5) | (cylinder >> 6);
    const unsigned format = sides == 2 ? 0x22 : 0x02;
    // The room left in this sector's share of the track goes in front of its address field.
    constexpr std::uint32_t kFields = (3 + 5 + 3 + 3 + 1 + kDataCodes + kChecksumCodes + 3) * 8 + 6 * 10;
    writer.sync_to(static_cast<std::uint32_t>(static_cast<std::uint64_t>(cells) * (slot + 1) / count) - kFields);
    writer.bytes({0xD5, 0xAA, 0x96});
    writer.codes({track_low, sector, track_high, format, track_low ^ sector ^ track_high ^ format});
    writer.bytes({0xDE, 0xAA, 0xFF});
    writer.sync(6);
    writer.bytes({0xD5, 0xAA, 0xAD});
    writer.codes({sector});
    std::array<std::uint8_t, kPayload> payload{};
    const auto source = sectors.subspan(static_cast<std::size_t>(sector) * kSonySectorSize, kSonySectorSize);
    std::copy(source.begin(), source.end(), payload.begin() + kTagSize);
    writer.data(payload);
    writer.bytes({0xDE, 0xAA, 0xFF});
  }
  while (writer.track.cells < cells) {
    writer.bits(1, 1);
  }
  return std::move(writer.track);
}

bool decode_sony_track(const Track& track, std::span<std::uint8_t> sectors, unsigned cylinder, unsigned side) {
  const std::vector<std::uint8_t> bytes = disk_bytes(track);
  const unsigned count = sony_sectors(cylinder);
  constexpr unsigned kNone = 0xFF;
  unsigned found = 0;
  unsigned sector = kNone; // the last good address field's
  for (std::size_t at = 0; at + 8 < bytes.size(); ++at) {
    if (bytes[at] != 0xD5 || bytes[at + 1] != 0xAA) {
      continue;
    }
    if (bytes[at + 2] == 0x96) {
      std::array<unsigned, 5> field{};
      unsigned check = 0;
      for (std::size_t part = 0; part < field.size(); ++part) {
        field[part] = kValues[bytes[at + 3 + part]];
        check ^= field[part];
      }
      const bool good = check == 0 && field[0] == (cylinder & 0x3F) && field[2] == ((side << 5) | (cylinder >> 6));
      sector = good && field[1] < count ? field[1] : kNone;
    } else if (bytes[at + 2] == 0xAD && sector != kNone) {
      constexpr std::size_t kLength = kDataCodes + kChecksumCodes;
      const std::size_t start = at + 4;
      if (start + kLength <= bytes.size() && kValues[bytes[at + 3]] == sector &&
          decode_sector(std::span(bytes).subspan(start, kLength),
                        sectors.subspan(static_cast<std::size_t>(sector) * kSonySectorSize, kSonySectorSize))) {
        found |= 1u << sector;
      }
      sector = kNone;
    }
  }
  return found == (1u << count) - 1;
}

} // namespace vitrine::devices::apple_disk
