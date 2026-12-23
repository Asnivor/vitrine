// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/imd/imd.h"

#include <algorithm>

// From the format's description in ImageDisk's own manual (Dave Dunfield).

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kEndOfComment = 0x1A;

class Reader {
public:
  Reader(std::span<const std::uint8_t> d, std::size_t at) : d_(d), at_(at) {}
  [[nodiscard]] bool done() const { return at_ >= d_.size(); }
  std::uint8_t byte() { return bytes(1)[0]; }
  std::span<const std::uint8_t> bytes(std::size_t count) {
    if (count > d_.size() - at_) {
      throw DiskFormatError("the ImageDisk file is cut short");
    }
    at_ += count;
    return d_.subspan(at_ - count, count);
  }

private:
  std::span<const std::uint8_t> d_;
  std::size_t at_;
};

} // namespace

bool is_imd(std::span<const std::uint8_t> d) {
  return d.size() > 4 && std::ranges::equal(d.first(4), std::string_view("IMD "));
}

std::vector<ImdTrack> parse_imd(std::span<const std::uint8_t> d) {
  const auto end = std::ranges::find(d, kEndOfComment);
  if (!is_imd(d) || end == d.end()) {
    throw DiskFormatError("not an ImageDisk image");
  }
  Reader r(d, static_cast<std::size_t>(end - d.begin()) + 1);
  std::vector<ImdTrack> tracks;
  while (!r.done()) {
    const int mode = r.byte(); // 500, 300 and 250 kbit/s FM, then the same MFM
    ImdTrack track;
    track.cylinder = r.byte();
    const int head = r.byte(); // with bits that say more maps follow the numbers
    const std::size_t count = r.byte();
    const int size = r.byte(); // 128 << size, or &FF: a map of sizes follows
    if (mode > 5 || (head & 0x3E) != 0 || (size > 6 && size != 0xFF)) {
      throw DiskFormatError("an ImageDisk track's header makes no sense");
    }
    track.side = head & 1;
    track.fm = mode < 3;
    track.high_density = mode % 3 == 0;
    const auto numbers = r.bytes(count);
    const auto cylinders = (head & 0x80) != 0 ? r.bytes(count) : std::span<const std::uint8_t>();
    const auto heads = (head & 0x40) != 0 ? r.bytes(count) : std::span<const std::uint8_t>();
    const auto sizes = size == 0xFF ? r.bytes(count * 2) : std::span<const std::uint8_t>();
    for (std::size_t i = 0; i < count; ++i) {
      TrackSector s;
      const std::size_t length =
          sizes.empty() ? std::size_t{128} << size : sizes[2 * i] | static_cast<std::size_t>(sizes[2 * i + 1]) << 8;
      s.c = cylinders.empty() ? static_cast<std::uint8_t>(track.cylinder) : cylinders[i];
      s.h = heads.empty() ? static_cast<std::uint8_t>(track.side) : heads[i];
      s.r = numbers[i];
      while (s.n < 7 && std::size_t{128} << s.n < length) {
        ++s.n;
      }
      const int kind = r.byte(); // 0: no data; else 1 and the sum of 1: all of one byte, 2: deleted, 4: a bad check
      if (kind > 8) {
        throw DiskFormatError("an ImageDisk sector is of an unknown kind");
      }
      if (kind == 0) {
        s.no_data = true;
      } else {
        const int flags = kind - 1;
        if ((flags & 1) != 0) {
          s.data.assign(length, r.byte());
        } else {
          const auto data = r.bytes(length);
          s.data.assign(data.begin(), data.end());
        }
        s.deleted = (flags & 2) != 0;
        s.data_crc_error = (flags & 4) != 0;
      }
      track.sectors.push_back(std::move(s));
    }
    tracks.push_back(std::move(track));
  }
  return tracks;
}

FluxDisk flux_from_imd(std::span<const std::uint8_t> d) {
  FluxDisk disk;
  for (const auto& t : parse_imd(d)) {
    if (!t.sectors.empty()) {
      disk.set_track(t.cylinder, t.side, build_fitting_track(t.sectors, t.fm, t.high_density));
    }
  }
  return disk;
}

} // namespace vitrine::devices
