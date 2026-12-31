// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/recorded_sectors.h"

#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/formats/vtech/vtech_disk.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <algorithm>
#include <functional>
#include <map>
#include <numeric>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

// Where each format keeps its sectors is as its own reader in devices/storage/floppy/formats has it. A mistake here
// can't spoil a file: ImageEdit reads the finished image again and compares every sector.

namespace vitrine::media {
namespace {

using Image = std::span<const std::uint8_t>;

struct Place {
  int cylinder = 0, side = 0, number = 0;
  std::size_t size = 0; // of its data
  std::size_t at = 0;   // where its data begins
  int stride = 1;       // 2: each byte is there twice
  enum class Sum : std::uint8_t {
    None,
    Mfm,   // over three A1s, the mark and the data, right behind them
    Fm,    // over the mark and the data
    Added, // the bytes added up, the low byte first
  } sum = Sum::None;
  bool one_byte = false; // ImageDisk's sector of one value: the byte itself is all there is
  bool damaged = false;
};
using Places = std::vector<Place>;

bool within(Image image, std::size_t at, std::size_t count) { return at <= image.size() && count <= image.size() - at; }

Places d88_places(Image image) {
  constexpr std::size_t kMedia = 0x1B, kTracks = 0x20, kHeader = 0x2B0, kSectorHeader = 16;
  Places out;
  const int sides = image[kMedia] == 0x30 || image[kMedia] == 0x40 ? 1 : 2;
  for (std::size_t entry = kTracks; entry < kHeader; entry += 4) {
    std::size_t at = le32(image, entry);
    if (at == 0 || !within(image, at, kSectorHeader)) {
      continue;
    }
    std::size_t count = le16(image, at + 4);
    if (count == 0x1000) { // from a converter that wrote it the wrong way round
      count = 0x10;
    }
    const int track = static_cast<int>((entry - kTracks) / 4);
    for (std::size_t n = 0; n < count && within(image, at, kSectorHeader); ++n) {
      const std::size_t size = le16(image, at + 14);
      const std::uint8_t status = image[at + 8];
      if (!within(image, at + kSectorHeader, size)) {
        break;
      }
      out.push_back({track / sides, track % sides, image[at + 2], size, at + kSectorHeader, 1, Place::Sum::None, false,
                     status == 0xA0 || status == 0xB0 || status == 0xF0});
      at += kSectorHeader + size;
    }
  }
  return out;
}

Places jv3_places(Image image) {
  constexpr std::size_t kEntries = 2901, kEntry = 3;
  Places out;
  std::size_t at = kEntries * kEntry + 1;
  for (std::size_t n = 0; n < kEntries; ++n) {
    const std::uint8_t track = image[n * kEntry], flags = image[n * kEntry + 2];
    const bool unused = track == 0xFF;
    const std::size_t size = std::size_t{128} << ((flags & 3U) ^ (unused ? 2U : 1U));
    if (!unused) {
      out.push_back({track, (flags & 0x10) != 0 ? 1 : 0, image[n * kEntry + 1], size, at, 1, Place::Sum::None, false,
                     (flags & 8) != 0 || !within(image, at, size)});
    }
    at += size;
  }
  return out;
}

Places fdi_places(Image image) {
  constexpr std::size_t kFirstTrack = 14, kSectorEntry = 7;
  Places out;
  const auto cylinders = le16(image, 4), sides = le16(image, 6), data = le16(image, 10);
  std::size_t at = kFirstTrack + le16(image, 12);
  for (std::uint32_t track = 0; track < cylinders * sides && within(image, at, kSectorEntry); ++track) {
    const std::size_t start = data + le32(image, at), count = image[at + 6];
    at += kSectorEntry;
    for (std::size_t n = 0; n < count && within(image, at, kSectorEntry); ++n, at += kSectorEntry) {
      const std::size_t size = std::size_t{128} << (image[at + 3] & 7);
      const std::uint8_t flags = image[at + 4];
      const std::size_t own = start + le16(image, at + 5);
      const bool whole = (flags & 0x3F) != 0 && (flags & 0x40) == 0; // a bit for a good sum; and "no data"
      out.push_back({static_cast<int>(track / sides), static_cast<int>(track % sides), image[at + 2], size, own, 1,
                     Place::Sum::None, false, !whole || !within(image, own, size)});
    }
  }
  return out;
}

Places imd_places(Image image) {
  constexpr std::size_t kTrackHeader = 5;
  Places out;
  auto at = static_cast<std::size_t>(std::ranges::find(image, std::uint8_t{0x1A}) - image.begin()) + 1;
  while (within(image, at, kTrackHeader)) {
    const int cylinder = image[at + 1], side = image[at + 2] & 1;
    const std::uint8_t maps = image[at + 2], code = image[at + 4];
    const std::size_t count = image[at + 3], numbers = at + kTrackHeader;
    at = numbers + count * ((maps & 0x80) != 0 ? 2 : 1) + ((maps & 0x40) != 0 ? count : 0);
    const std::size_t sizes = at;
    if (code == 0xFF) {
      at += 2 * count;
    }
    for (std::size_t n = 0; n < count && at < image.size(); ++n) {
      const std::size_t size = code == 0xFF ? le16(image, sizes + 2 * n) : std::size_t{128} << (code & 7);
      const std::uint8_t kind = image[at]; // 0: none; even: one value for all of it; from 5 on read with an error
      const bool one = kind != 0 && kind % 2 == 0;
      out.push_back({cylinder, side, image[numbers + n], size, at + 1, 1, Place::Sum::None, one, kind == 0 || kind > 4});
      at += 1 + (kind == 0 ? 0 : one ? 1 : size);
    }
  }
  return out;
}

bool three(Image image, std::size_t at, std::uint8_t value) {
  return within(image, at, 3) && image[at] == value && image[at + 1] == value && image[at + 2] == value;
}

// The Oric's older images: whole sectors of 256 bytes, side after side.
Places plain_oric_places(Image image) {
  constexpr std::size_t kSize = 256, kJasminSectors = 17, kJasminTracks = 41;
  constexpr std::string_view kMark = "ORICDISK";
  const bool header = std::ranges::equal(image.first(kMark.size()), kMark, {}, {},
                                         [](char c) { return static_cast<std::uint8_t>(c); });
  const std::size_t start = header ? kSize : 0;
  const std::size_t tracks = header ? le32(image, 12) : kJasminTracks;
  const std::size_t sectors = header ? le32(image, 16) : kJasminSectors;
  Places out;
  for (std::size_t n = 0; sectors != 0 && tracks != 0 && within(image, start + n * kSize, kSize); ++n) {
    const std::size_t track = n / sectors;
    out.push_back({static_cast<int>(track % tracks), static_cast<int>(track / tracks),
                   static_cast<int>(n % sectors + 1), kSize, start + n * kSize});
  }
  return out;
}

Places oric_places(Image image) {
  constexpr std::size_t kHeader = 256, kSlot = 6400;
  if (!devices::is_oric_mfm_disk(image)) {
    return plain_oric_places(image);
  }
  Places out;
  const auto sides = le32(image, 8), tracks = le32(image, 12);
  const bool by_side = le32(image, 16) == 1;
  for (std::uint32_t slot = 0; slot < sides * tracks && within(image, kHeader + slot * kSlot, kSlot); ++slot) {
    const auto track = image.subspan(kHeader + slot * kSlot, kSlot);
    const auto cylinder = static_cast<int>(by_side ? slot % tracks : slot / sides);
    const auto side = static_cast<int>(by_side ? slot / tracks : slot % sides);
    std::size_t id = 0; // where the last ID mark was
    for (std::size_t i = 0; i + 4 < track.size(); ++i) {
      if (!three(track, i, 0xA1)) {
        continue;
      }
      const std::size_t mark = i + 3;
      if (track[mark] == 0xFE) {
        id = mark;
        i = mark + 6;
      } else if ((track[mark] == 0xFB || track[mark] == 0xF8) && id != 0 && within(track, id, 7)) {
        const std::size_t size = std::size_t{128} << (track[id + 4] & 3);
        if (within(track, mark, size + 3)) {
          out.push_back({cylinder, side, track[id + 3], size, kHeader + slot * kSlot + mark + 1, 1, Place::Sum::Mfm});
        }
        i = mark + size + 2;
        id = 0;
      }
    }
  }
  return out;
}

Places dmk_places(Image image) {
  constexpr std::size_t kHeader = 16, kTable = 0x80, kIdBytes = 7;
  Places out;
  const std::size_t tracks = image[1], length = le16(image, 2), sides = (image[4] & 0x10) != 0 ? 1 : 2;
  const std::size_t single = (image[4] & 0xC0) != 0 ? 1 : 2; // how often a byte of single density is there
  for (std::size_t n = 0; n < tracks * sides && within(image, kHeader + n * length, length); ++n) {
    const auto track = image.subspan(kHeader + n * length, length);
    std::vector<std::size_t> ids;
    for (std::size_t i = 0; i < kTable / 2 && le16(track, 2 * i) != 0; ++i) {
      ids.push_back(le16(track, 2 * i));
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
      const bool mfm = (ids[i] & 0x8000) != 0;
      const std::size_t id = ids[i] & 0x3FFF, stride = mfm ? 1 : single;
      const std::size_t limit = i + 1 < ids.size() ? std::min(ids[i + 1] & 0x3FFF, length) : length;
      if (id < kTable || !within(track, id, kIdBytes * stride) || track[id] != 0xFE) {
        continue;
      }
      const std::size_t size = std::size_t{128} << (track[id + 4 * stride] & 3);
      for (std::size_t mark = id + kIdBytes * stride; mark + (size + 3) * stride <= limit; mark += stride) {
        const std::uint8_t before = mfm ? 0xA1 : 0;
        if (track[mark] >= 0xF8 && track[mark] <= 0xFB && track[mark - (mfm ? 1 : 2) * stride] == before &&
            track[mark - (mfm ? 2 : 3) * stride] == before) {
          out.push_back({static_cast<int>(n / sides), static_cast<int>(n % sides), track[id + 3 * stride], size,
                         kHeader + n * length + mark + stride, static_cast<int>(stride),
                         mfm ? Place::Sum::Mfm : Place::Sum::Fm});
          break;
        }
      }
    }
  }
  return out;
}

Places vtech_places(Image image) {
  Places out;
  for (const auto& sector : devices::read_vtech_disk(image)) {
    out.push_back({sector.track, 0, sector.sector, sector.data.size(),
                   static_cast<std::size_t>(sector.data.data() - image.data()), 1, Place::Sum::Added});
  }
  return out;
}

Places places_of(Image image, std::string_view format) {
  return format == "d88"        ? d88_places(image)
         : format == "jv3"      ? jv3_places(image)
         : format == "fdi"      ? fdi_places(image)
         : format == "imd"      ? imd_places(image)
         : format == "oric"     ? oric_places(image)
         : format == "vtechdsk" ? vtech_places(image)
                                : dmk_places(image);
}

void put(std::vector<std::uint8_t>& image, const Place& place, std::span<const std::uint8_t> data) {
  const auto stride = static_cast<std::size_t>(place.stride);
  if (place.sum == Place::Sum::Added) {
    const auto end = std::ranges::copy(data, image.begin() + static_cast<std::ptrdiff_t>(place.at)).out;
    const unsigned total = std::accumulate(data.begin(), data.end(), 0U);
    if (image.end() - end >= 2) {
      end[0] = static_cast<std::uint8_t>(total);
      end[1] = static_cast<std::uint8_t>(total >> 8);
    }
    return;
  }
  std::size_t at = place.at;
  std::uint16_t sum = devices::crc16::kInit;
  const auto store = [&](std::uint8_t byte) {
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), stride, byte);
    at += stride;
  };
  if (place.sum == Place::Sum::Mfm) {
    for (int n = 0; n < 3; ++n) {
      sum = devices::crc16::update(sum, 0xA1);
    }
  }
  if (place.sum != Place::Sum::None) {
    sum = devices::crc16::update(sum, image[place.at - stride]);
  }
  for (const std::uint8_t byte : data) {
    store(byte);
    sum = devices::crc16::update(sum, byte);
  }
  if (place.sum != Place::Sum::None) {
    store(static_cast<std::uint8_t>(sum >> 8U));
    store(static_cast<std::uint8_t>(sum));
  }
}

} // namespace

bool can_patch_recorded(std::string_view format) {
  constexpr std::string_view kFormats[] = {"d88", "dmk", "jv3", "oric", "imd", "fdi", "vtechdsk"};
  return std::ranges::find(kFormats, format) != std::end(kFormats);
}

void patch_recorded(std::vector<std::uint8_t>& image, std::string_view format, const EditSource& disk,
                    const FluxLayout& layout) {
  std::map<std::tuple<int, int, int>, Place> places;
  for (const Place& place : places_of(image, format)) {
    // of two with one number, the one that can be read
    if (const auto [it, fresh] = places.try_emplace({place.cylinder, place.side, place.number}, place);
        !fresh && it->second.damaged) {
      it->second = place;
    }
  }
  const auto size = static_cast<std::size_t>(layout.sector_size), units = size / EditSource::kUnit;
  std::map<std::size_t, std::vector<std::uint8_t>, std::greater<>> larger; // by place, the last first
  for (std::size_t n = 0; n < disk.size() / size; ++n) {
    const auto changed = disk.changed().begin() + static_cast<std::ptrdiff_t>(n * units);
    if (std::find(changed, changed + static_cast<std::ptrdiff_t>(units), true) ==
        changed + static_cast<std::ptrdiff_t>(units)) {
      continue;
    }
    const auto track = static_cast<int>(n) / layout.sectors;
    const auto it = places.find(
        {track / layout.sides, track % layout.sides, static_cast<int>(n) % layout.sectors + layout.first_sector});
    if (it == places.end()) {
      throw std::runtime_error("the image leaves out a sector that has to change");
    }
    const Place& place = it->second;
    if (place.damaged || place.size != size) {
      throw std::runtime_error("a sector that has to change is protected or damaged");
    }
    auto data = disk.bytes(n * size, size);
    if (!place.one_byte) {
      put(image, place, data);
    } else if (std::ranges::all_of(data, [&](std::uint8_t byte) { return byte == data[0]; })) {
      image[place.at] = data[0];
    } else {
      larger.emplace(place.at, std::move(data));
    }
  }
  for (const auto& [at, data] : larger) { // from the end, so that the places before stay right
    const auto it = image.begin() + static_cast<std::ptrdiff_t>(at);
    --*(it - 1); // the kind: now with all its bytes
    image.insert(image.erase(it), data.begin(), data.end());
  }
}

} // namespace vitrine::media
