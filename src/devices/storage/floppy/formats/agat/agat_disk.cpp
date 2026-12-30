// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The track format is the controller's manual's (agatcomp.ru, "Контроллер НГМД 840К", 3.089.023), the AIM layout as
// MAME's src/lib/formats/aim_dsk.cpp reads it (BSD-3-Clause, Sergey Svishchev).

#include "devices/storage/floppy/formats/agat/agat_disk.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices::agat_disk {
namespace {

using Byte = std::uint8_t;

constexpr std::size_t kTrackBytes = 6250; // a turn at 300 rpm and 250 kbit/s
constexpr std::size_t kFirstGap = 13;
constexpr std::size_t kDataGap = 5;
constexpr std::size_t kSectorGap = 22;
constexpr Byte kGap = 0xAA;
constexpr Byte kBeforeSync = 0xA4;
constexpr Byte kSync = 0xFF;
constexpr Byte kFieldEnd = 0x5A;
constexpr std::array<Byte, 2> kAddressMark = {0x95, 0x6A};
constexpr std::array<Byte, 2> kDataMark = {0x6A, 0x95};
constexpr Byte kUsualVolume = 0xFE;

constexpr std::size_t kLongestComment = 256;
constexpr std::string_view kEmulatorHeader = "Agathe emulator virtual disk";
constexpr std::size_t kEmulatorHeaderSize = 256;

constexpr std::size_t kAimWords = 6464;
constexpr std::size_t kAimTrack = kAimWords * 2;
constexpr std::size_t kAimSize = kAimTrack * kTracks;
// What an AIM word's second byte says of its first.
constexpr Byte kAimData = 0x00;
constexpr Byte kAimSync = 0x01;
constexpr Byte kAimSyncToo = 0x80;
constexpr Byte kAimTrackEnd = 0x02;
constexpr Byte kAimIndex = 0x03;

constexpr std::size_t kNibSector = 282;
constexpr std::size_t kNibTrack = kNibSector * kSectors;
constexpr std::size_t kNibSize = kNibTrack * kTracks;

// The sum has each carry added to the next byte.
class Checksum {
public:
  void add(Byte value) {
    const int sum = sum_ + value + carry_;
    sum_ = sum & 0xFF;
    carry_ = sum >> 8;
  }
  [[nodiscard]] Byte value() const { return static_cast<Byte>(sum_); }

private:
  int sum_ = 0;
  int carry_ = 0;
};

void put(Track& track, Byte value, bool sync = false) {
  track.bytes.push_back(value);
  track.sync.push_back(sync ? 1 : 0);
}
void put_gap(Track& track, std::size_t count) {
  for (std::size_t index = 0; index < count; ++index) {
    put(track, kGap);
  }
}
void put_sync(Track& track, const std::array<Byte, 2>& mark) {
  put(track, kBeforeSync);
  put(track, kSync, true);
  put(track, mark[0]);
  put(track, mark[1]);
}
// An address field of four bytes, and the data after it.
void put_field(Track& track, std::span<const Byte> address, std::span<const Byte> data) {
  put_sync(track, kAddressMark);
  for (const Byte value : address) {
    put(track, value);
  }
  put_gap(track, kDataGap);
  put_sync(track, kDataMark);
  for (const Byte value : data) {
    put(track, value);
  }
}
// `address_end` is the usual kFieldEnd, but for disks that are protected by another.
void put_sector(Track& track, Byte volume, Byte number, Byte sector, Byte address_end, std::span<const Byte> data) {
  put_field(track, std::array{volume, number, sector, address_end}, data);
  Checksum sum;
  for (const Byte value : data) {
    sum.add(value);
  }
  put(track, sum.value());
  put(track, kFieldEnd);
  put_gap(track, kSectorGap);
}

// Where the sectors of a .dsk begin, if it is one.
std::optional<std::size_t> raw_start(std::span<const Byte> data) {
  if (data.size() < kRawSize) {
    return std::nullopt;
  }
  const bool header = std::equal(kEmulatorHeader.begin(), kEmulatorHeader.end(), data.begin(),
                                 [](char wanted, Byte found) { return static_cast<Byte>(wanted) == found; });
  const std::size_t start = header ? kEmulatorHeaderSize : 0;
  const bool fits = data.size() >= start + kRawSize && data.size() <= start + kRawSize + kLongestComment;
  return fits ? std::optional<std::size_t>(start) : std::nullopt;
}

} // namespace

Track make_track(std::uint8_t volume, std::uint8_t track, std::span<const std::uint8_t, kSectors * kSectorSize> data) {
  Track made;
  made.bytes.reserve(kTrackBytes);
  made.sync.reserve(kTrackBytes);
  put_gap(made, kFirstGap);
  for (std::size_t sector = 0; sector < kSectors; ++sector) {
    put_sector(made, volume, track, static_cast<Byte>(sector), kFieldEnd,
               data.subspan(sector * kSectorSize, kSectorSize));
  }
  return made;
}

bool Image::recognises(std::span<const std::uint8_t> data) {
  return data.size() == kAimSize || data.size() == kNibSize || raw_start(data).has_value();
}

Image Image::load(std::span<const std::uint8_t> data, std::string_view extension) {
  Image image;
  if (data.size() == kAimSize) {
    image.load_aim(data);
  } else if (data.size() == kNibSize) {
    image.load_nib(data);
  } else if (raw_start(data)) {
    image.load_raw(data);
  } else {
    throw std::runtime_error("Not an Agat 840K disk: a ." + std::string(extension) + " file of " +
                             std::to_string(data.size()) + " bytes");
  }
  image.loaded_ = image.tracks_;
  image.written_.assign(kTracks, false);
  return image;
}

void Image::load_raw(std::span<const std::uint8_t> data) {
  raw_ = true;
  const std::size_t start = raw_start(data).value_or(0);
  before_.assign(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(start));
  after_.assign(data.begin() + static_cast<std::ptrdiff_t>(start + kRawSize), data.end());
  constexpr std::size_t kTrackData = kSectors * kSectorSize;
  for (std::size_t index = 0; index < kTracks; ++index) {
    const auto sectors = data.subspan(start + index * kTrackData).first<kTrackData>();
    tracks_.push_back(make_track(kUsualVolume, static_cast<Byte>(index), sectors));
  }
}

void Image::load_aim(std::span<const std::uint8_t> data) {
  for (std::size_t index = 0; index < kTracks; ++index) {
    const auto words = data.subspan(index * kAimTrack, kAimTrack);
    // The turn begins at the index hole, where the file has it.
    std::size_t first = 0;
    std::size_t length = kAimWords;
    for (std::size_t word = 0; word < kAimWords; ++word) {
      const Byte mark = words[word * 2 + 1];
      if (mark == kAimIndex) {
        first = word;
      } else if (mark == kAimTrackEnd) {
        length = word;
      }
    }
    if (first >= length) {
      first = 0;
    }
    Track track;
    std::size_t since_sync = 0;
    bool address = false; // in an address field, or the gap after it
    for (std::size_t count = 0; count < length; ++count) {
      const std::size_t word = (first + count) % length;
      const Byte value = words[word * 2];
      const Byte mark = words[word * 2 + 1];
      if (mark == kAimSync || mark == kAimSyncToo) {
        // The copier shortened the gap before a data field to less than the machine's own programs need.
        constexpr std::size_t kAddressField = 6;
        for (; address && since_sync <= kAddressField + kDataGap; ++since_sync) {
          put(track, kGap);
        }
        if (track.bytes.empty()) {
          put(track, kGap);
        }
        track.bytes.back() = kBeforeSync;
        put(track, kSync, true);
        since_sync = 0;
      } else if (mark == kAimData) {
        if (since_sync == 0) {
          address = value == kAddressMark[0];
        }
        put(track, value);
        ++since_sync;
      }
    }
    if (track.bytes.size() < kTrackBytes) {
      put_gap(track, kTrackBytes - track.bytes.size());
    }
    tracks_.push_back(std::move(track));
  }
}

void Image::load_nib(std::span<const std::uint8_t> data) {
  // Each sector as the bytes after a gap of thirteen: 95 6A, volume, track, sector and an end; a gap of three; 6A 95,
  // the data, its checksum and an end. A protected disk may have more bytes after that end, in place of the next gap's
  // first ones, and a field that runs on through the sectors after it, which then have no 95 6A.
  constexpr std::size_t kMark = 13;
  constexpr std::size_t kVolume = 15;
  constexpr std::size_t kAddressEnd = 18;
  constexpr std::size_t kData = 24;
  constexpr std::size_t kMostTail = 10;
  for (std::size_t index = 0; index < kTracks; ++index) {
    Track track;
    put_gap(track, kFirstGap);
    const auto turn = data.subspan(index * kNibTrack, kNibTrack);
    const auto marked = [&](std::size_t sector) {
      return turn[sector * kNibSector + kMark] == kAddressMark[0] &&
             turn[sector * kNibSector + kMark + 1] == kAddressMark[1];
    };
    for (std::size_t sector = 0; sector < kSectors; ++sector) {
      const auto bytes = turn.subspan(sector * kNibSector);
      std::size_t next = sector + 1;
      while (marked(sector) && next < kSectors && !marked(next)) {
        ++next;
      }
      if (next > sector + 1) {
        put_field(track, bytes.subspan(kVolume, 4), bytes.subspan(kData, (next - sector) * kNibSector - kData));
        put_gap(track, kSectorGap);
        sector = next - 1;
        continue;
      }
      put_sector(track, bytes[kVolume], bytes[kVolume + 1], bytes[kVolume + 2], bytes[kAddressEnd],
                 bytes.subspan(kData, kSectorSize));
      if (marked(sector)) {
        auto tail = turn.subspan(next % kSectors * kNibSector, kMostTail);
        while (!tail.empty() && tail.back() == kGap) {
          tail = tail.first(tail.size() - 1);
        }
        std::ranges::copy(tail, track.bytes.end() - kSectorGap);
      }
    }
    tracks_.push_back(std::move(track));
  }
}

void Image::write(std::size_t track, std::size_t position, std::uint8_t value, bool sync) {
  Track& changed = tracks_[track];
  changed.bytes[position] = value;
  changed.sync[position] = sync ? 1 : 0;
  written_[track] = true;
}

bool Image::has_writes() const { return std::ranges::find(written_, true) != written_.end(); }

std::array<std::optional<Sector>, kSectors> Image::sectors(std::size_t index) const {
  const Track& track = tracks_[index];
  const std::size_t length = track.bytes.size();
  const auto at = [&](std::size_t position) { return track.bytes[position % length]; };
  std::array<std::optional<Sector>, kSectors> found;
  std::optional<std::size_t> number; // of the address field last seen
  Sector sector;
  for (std::size_t position = 0; position < length; ++position) {
    if (track.sync[position] == 0) {
      continue;
    }
    const std::size_t field = position + 1;
    if (at(field) == kAddressMark[0] && at(field + 1) == kAddressMark[1]) {
      sector.volume = at(field + 2);
      sector.track = at(field + 3);
      number = at(field + 4);
    } else if (at(field) == kDataMark[0] && at(field + 1) == kDataMark[1] && number && *number < kSectors) {
      Checksum sum;
      for (std::size_t byte = 0; byte < kSectorSize; ++byte) {
        sector.data[byte] = at(field + 2 + byte);
        sum.add(sector.data[byte]);
      }
      sector.good = at(field + 2 + kSectorSize) == sum.value();
      found[*number] = sector;
      number.reset();
    }
  }
  return found;
}

Image::Export Image::export_image() const {
  if (!raw_) {
    return {as_aim(), "aim"};
  }
  std::vector<std::uint8_t> data = before_;
  data.reserve(before_.size() + kRawSize + after_.size());
  for (std::size_t index = 0; index < kTracks; ++index) {
    for (const auto& sector : sectors(index)) {
      if (!sector || !sector->good || sector->track != index) {
        return {as_aim(), "aim"};
      }
      data.insert(data.end(), sector->data.begin(), sector->data.end());
    }
  }
  data.insert(data.end(), after_.begin(), after_.end());
  return {std::move(data), "dsk"};
}

std::vector<std::uint8_t> Image::as_aim() const {
  std::vector<std::uint8_t> data;
  data.reserve(kAimSize);
  for (const Track& track : tracks_) {
    const std::size_t length = std::min(track.bytes.size(), kAimWords);
    for (std::size_t position = 0; position < kAimWords; ++position) {
      if (position < length) {
        const bool sync = track.sync[position] != 0;
        data.push_back(sync ? Byte{0} : track.bytes[position]);
        data.push_back(sync ? kAimSync : kAimData);
      } else {
        data.push_back(position == length ? Byte{0} : kGap);
        data.push_back(position == length ? kAimTrackEnd : kAimData);
      }
    }
  }
  return data;
}

void Image::sync_state(emu::StateArchive& archive) {
  archive.section("agat_disk", 1, [&] {
    archive.sync("protected", protected_);
    for (std::size_t index = 0; index < kTracks; ++index) {
      const bool was_written = written_[index];
      bool written = was_written;
      archive.sync("written", written);
      written_[index] = written;
      if (written) {
        archive.sync_array("bytes", std::span(tracks_[index].bytes));
        archive.sync_array("sync", std::span(tracks_[index].sync));
      } else if (was_written) {
        tracks_[index] = loaded_[index];
      }
    }
  });
}

} // namespace vitrine::devices::agat_disk
