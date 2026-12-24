// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/imd/imd.h"

#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <string_view>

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

// Above this many cells a revolution is of 500 kbit/s.
constexpr int kHighDensityCells = 150'000;

void append_track(std::vector<std::uint8_t>& out, int cylinder, int side, bool fm, bool high_density,
                  std::vector<DecodedSector> sectors) {
  constexpr std::size_t kMostSectors = 255;
  // a sector whose header can't be read is one that no program finds, and the format has no way to say so
  std::erase_if(sectors, [](const DecodedSector& s) { return !s.id_crc_ok || (s.n & 7) > 6; });
  if (sectors.empty()) {
    return;
  }
  sectors.resize(std::min(sectors.size(), kMostSectors));
  const auto cylinder_byte = static_cast<std::uint8_t>(cylinder);
  const auto side_byte = static_cast<std::uint8_t>(side);
  const bool cylinder_map = std::ranges::any_of(sectors, [&](const DecodedSector& s) { return s.c != cylinder_byte; });
  const bool side_map = std::ranges::any_of(sectors, [&](const DecodedSector& s) { return s.h != side_byte; });
  const bool size_map = std::ranges::any_of(sectors, [&](const DecodedSector& s) { return s.n != sectors.front().n; });
  out.push_back(static_cast<std::uint8_t>((high_density ? 0 : 2) + (fm ? 0 : 3)));
  out.push_back(cylinder_byte);
  out.push_back(static_cast<std::uint8_t>(side | (cylinder_map ? 0x80 : 0) | (side_map ? 0x40 : 0)));
  out.push_back(static_cast<std::uint8_t>(sectors.size()));
  out.push_back(size_map ? std::uint8_t{0xFF} : sectors.front().n);
  for (const DecodedSector& s : sectors) {
    out.push_back(s.r);
  }
  if (cylinder_map) {
    for (const DecodedSector& s : sectors) {
      out.push_back(s.c);
    }
  }
  if (side_map) {
    for (const DecodedSector& s : sectors) {
      out.push_back(s.h);
    }
  }
  if (size_map) {
    for (const DecodedSector& s : sectors) {
      out.push_back(static_cast<std::uint8_t>(s.size_bytes()));
      out.push_back(static_cast<std::uint8_t>(s.size_bytes() >> 8));
    }
  }
  for (const DecodedSector& s : sectors) {
    if (!s.has_data) {
      out.push_back(0);
      continue;
    }
    auto data = s.data;
    data.resize(static_cast<std::size_t>(s.size_bytes()));
    const bool one_byte = std::ranges::all_of(data, [&](std::uint8_t b) { return b == data.front(); });
    out.push_back(static_cast<std::uint8_t>(1 + (one_byte ? 1 : 0) + (s.deleted ? 2 : 0) + (s.data_crc_ok ? 0 : 4)));
    if (one_byte) {
      out.push_back(data.front());
    } else {
      out.insert(out.end(), data.begin(), data.end());
    }
  }
}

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

std::vector<std::uint8_t> imd_from_flux(const FluxDisk& disk) {
  // (a core knows no date, so the file has none that means anything)
  constexpr std::string_view kText = "IMD 1.18: 01/01/1980 00:00:00\r\nWritten by Vitrine\r\n\x1A";
  std::vector<std::uint8_t> out(kText.begin(), kText.end());
  WeakBitRng rng;
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    for (int side = 0; side < disk.sides(); ++side) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        continue;
      }
      const bool high_density = track->cell_count() > kHighDensityCells;
      append_track(out, cylinder, side, true, high_density, fm_format::decode_sectors(*track, rng));
      append_track(out, cylinder, side, false, high_density, mfm_format::decode_sectors(*track, rng));
    }
  }
  return out;
}

} // namespace vitrine::devices
