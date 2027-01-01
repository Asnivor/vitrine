// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/lib/formats/victor9k_dsk.cpp (the zones and the tracks' layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/victor9000/victor_disk.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

struct Zone {
  int sectors;
  int turns_a_minute;
  std::uint32_t bits; // in a turn
};
constexpr std::array<Zone, 9> kZones = {{
    {19, 252, 111'794},
    {18, 267, 105'485},
    {17, 283, 99'552},
    {16, 300, 93'896},
    {15, 321, 88'028},
    {14, 342, 82'372},
    {13, 368, 76'540},
    {12, 401, 70'249},
    {11, 417, 67'544},
}};
// The first track of each zone from the second on. The upper side starts one zone further in.
constexpr std::array<int, 7> kLowerZones = {4, 16, 27, 38, 48, 60, 71};
constexpr std::array<int, 7> kUpperZones = {8, 19, 30, 40, 52, 63, 75};

constexpr std::size_t kLowerSectors = 1224;
constexpr std::size_t kAllSectors = 2391;

constexpr std::uint8_t kHeaderMark = 0x07;
constexpr std::uint8_t kDataMark = 0x08;
constexpr int kSideFlag = 0x80;

const Zone& zone_of(int side, int track) {
  const auto& starts = side == 0 ? kLowerZones : kUpperZones;
  const auto passed = std::ranges::count_if(starts, [&](int start) { return track >= start; });
  return kZones[static_cast<std::size_t>(passed + side)];
}

// Commodore's code: five bits for each four.
constexpr std::array<std::uint8_t, 16> kCode = {0x0A, 0x0B, 0x12, 0x13, 0x0E, 0x0F, 0x16, 0x17,
                                                0x09, 0x19, 0x1A, 0x1B, 0x0D, 0x1D, 0x1E, 0x15};
constexpr int kNotCode = -1;
constexpr std::array<int, 32> kDecode = [] {
  std::array<int, 32> table{};
  table.fill(kNotCode);
  for (std::size_t value = 0; value < kCode.size(); ++value) {
    table[kCode[value]] = static_cast<int>(value);
  }
  return table;
}();

class TrackWriter {
public:
  explicit TrackWriter(std::uint32_t bits) {
    track_.bit_count = bits;
    track_.bits.resize((bits + 7) / 8);
  }

  void put(int value, int count) {
    for (int bit = count - 1; bit >= 0 && at_ < track_.bit_count; --bit) {
      track_.set_bit(at_, (value >> bit & 1) != 0);
      ++at_;
    }
  }
  void sync(int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      put(0x3FF, 10);
    }
  }
  void byte(int value) {
    put(kCode[static_cast<std::size_t>(value >> 4 & 15)], 5);
    put(kCode[static_cast<std::size_t>(value & 15)], 5);
  }
  void gap(int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
      put(0x55, 8);
    }
  }
  [[nodiscard]] GcrDisk::Track finish() {
    while (at_ < track_.bit_count) {
      put(1, 2);
    }
    return std::move(track_);
  }

private:
  GcrDisk::Track track_;
  std::uint32_t at_ = 0;
};

class TrackReader {
public:
  explicit TrackReader(const GcrDisk::Track& track) : track_(track) {}

  // To the first bit after a sync, from `at`; false when a whole turn has none.
  bool find_sync() {
    constexpr int kSyncBits = 10;
    int ones = 0;
    for (std::uint32_t step = 0; step < track_.bit_count + kSyncBits; ++step) {
      const bool bit = track_.bit(at_);
      if (!bit && ones >= kSyncBits) {
        return true;
      }
      ones = bit ? ones + 1 : 0;
      advance();
    }
    return false;
  }
  // The next byte, or -1 if it isn't one.
  int byte() {
    const int high = kDecode[static_cast<std::size_t>(five())];
    const int low = kDecode[static_cast<std::size_t>(five())];
    return high == kNotCode || low == kNotCode ? -1 : high << 4 | low;
  }
  [[nodiscard]] std::uint32_t at() const { return at_; }

private:
  int five() {
    int value = 0;
    for (int bit = 0; bit < 5; ++bit) {
      value = value << 1 | (track_.bit(at_) ? 1 : 0);
      advance();
    }
    return value;
  }
  void advance() { at_ = at_ + 1 == track_.bit_count ? 0 : at_ + 1; }

  const GcrDisk::Track& track_;
  std::uint32_t at_ = 0;
};

GcrDisk::Track make_track(int side, int track, std::span<const std::uint8_t> data) {
  const Zone& zone = zone_of(side, track);
  TrackWriter writer(zone.bits);
  const int number = track | (side != 0 ? kSideFlag : 0);
  for (int sector = 0; sector < zone.sectors; ++sector) {
    writer.sync(15);
    writer.byte(kHeaderMark);
    writer.byte(number);
    writer.byte(sector);
    writer.byte(number + sector);
    writer.gap(8);
    writer.sync(5);
    writer.byte(kDataMark);
    int sum = 0;
    for (const std::uint8_t value : data.subspan(static_cast<std::size_t>(sector) * VictorDisk::kSectorBytes,
                                                 VictorDisk::kSectorBytes)) {
      writer.byte(value);
      sum += value;
    }
    writer.byte(sum & 0xFF);
    writer.byte(sum >> 8 & 0xFF);
    writer.gap(8);
  }
  return writer.finish();
}

} // namespace

bool VictorDisk::is_image_size(std::size_t bytes) {
  return bytes == kLowerSectors * kSectorBytes || bytes == kAllSectors * kSectorBytes;
}

bool VictorDisk::is_image(std::span<const std::uint8_t> image) {
  // The label in the first sector has the sectors' size.
  constexpr std::size_t kSizeAt = 26;
  return is_image_size(image.size()) && image[kSizeAt] == 0x00 && image[kSizeAt + 1] == 0x02;
}

int VictorDisk::speed_of(int side, int track) { return zone_of(side, track).turns_a_minute; }

int VictorDisk::sectors_of(int side, int track) { return zone_of(side, track).sectors; }

std::uint32_t VictorDisk::bits_of(int side, int track) { return zone_of(side, track).bits; }

VictorDisk VictorDisk::from_sectors(std::span<const std::uint8_t> image) {
  if (!is_image_size(image.size())) {
    throw GcrFormatError("This isn't a Victor 9000 disk: one has 626,688 bytes on one side, or 1,224,192 on two.");
  }
  VictorDisk disk;
  disk.double_sided_ = image.size() > kLowerSectors * kSectorBytes;
  std::size_t offset = 0;
  for (int side = 0; side < (disk.double_sided_ ? kSides : 1); ++side) {
    for (int track = 0; track < kTracks; ++track) {
      const std::size_t bytes = static_cast<std::size_t>(sectors_of(side, track)) * kSectorBytes;
      disk.tracks_[index(side, track)] = make_track(side, track, image.subspan(offset, bytes));
      offset += bytes;
    }
  }
  return disk;
}

void VictorDisk::write_bit(int side, int track, std::uint32_t at, bool bit) {
  const std::size_t which = index(side, track);
  if (tracks_[which].bit_count == 0) {
    return;
  }
  if (written_[which] == 0) {
    written_[which] = 1;
    originals_[which] = tracks_[which];
    has_writes_ = true;
  }
  tracks_[which].set_bit(at, bit);
}

std::optional<std::vector<std::uint8_t>> VictorDisk::read_sector(int side, int track, int sector) const {
  const Track& bits = tracks_[index(side, track)];
  if (bits.bit_count == 0) {
    return std::nullopt;
  }
  TrackReader reader(bits);
  const int number = track | (side != 0 ? kSideFlag : 0);
  constexpr int kMostSyncs = 80; // more than a track has
  for (int count = 0; count < kMostSyncs && reader.find_sync(); ++count) {
    if (reader.byte() != kHeaderMark || reader.byte() != number || reader.byte() != sector ||
        reader.byte() != ((number + sector) & 0xFF)) {
      continue;
    }
    if (!reader.find_sync() || reader.byte() != kDataMark) {
      continue;
    }
    std::vector<std::uint8_t> data(kSectorBytes);
    int sum = 0;
    bool good = true;
    for (std::uint8_t& value : data) {
      const int byte = reader.byte();
      good = good && byte >= 0;
      value = static_cast<std::uint8_t>(byte & 0xFF);
      sum += value;
    }
    const int low = reader.byte();
    const int high = reader.byte();
    if (good && low == (sum & 0xFF) && high == (sum >> 8 & 0xFF)) {
      return data;
    }
  }
  return std::nullopt;
}

VictorDisk::Sectors VictorDisk::sectors() const {
  Sectors all;
  for (int side = 0; side < (double_sided_ ? kSides : 1); ++side) {
    for (int track = 0; track < kTracks; ++track) {
      for (int sector = 0; sector < sectors_of(side, track); ++sector) {
        const auto data = read_sector(side, track, sector);
        all.complete = all.complete && data.has_value();
        const std::size_t start = all.image.size();
        all.image.resize(start + kSectorBytes);
        if (data) {
          std::ranges::copy(*data, all.image.begin() + static_cast<std::ptrdiff_t>(start));
        }
      }
    }
  }
  return all;
}

void VictorDisk::sync_writes(emu::StateArchive& archive) {
  archive.section("victor_disk", 1, [&] {
    archive.sync("write_protected", write_protected);
    std::array<std::uint8_t, kAllTracks> written = written_;
    archive.sync_array("written", std::span(written));
    has_writes_ = false;
    for (std::size_t which = 0; which < kAllTracks; ++which) {
      if (archive.is_reading()) {
        if (written_[which] != 0) {
          tracks_[which] = originals_[which];
        }
        if (written[which] != 0) {
          originals_[which] = tracks_[which];
        }
      }
      if (written[which] != 0) {
        has_writes_ = true;
        archive.sync_array("bits", std::span(tracks_[which].bits));
      }
    }
    written_ = written;
  });
}

} // namespace vitrine::devices
