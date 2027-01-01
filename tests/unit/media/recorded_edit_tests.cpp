// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Files put on disks whose images record them track by track, where the sectors are written back in place: D88, DMK,
// JV3, the Oric's MFM_DISK, ImageDisk and FDI.

#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr int kCylinders = 80, kSides = 2, kSectors = 9;
constexpr std::size_t kSector = 512;

Bytes letters(std::size_t count) {
  Bytes out(count);
  for (std::size_t i = 0; i < count; ++i) {
    out[i] = static_cast<std::uint8_t>(i * 7 + i / 251);
  }
  return out;
}

void put16(Bytes& out, std::size_t value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

std::span<const std::uint8_t> sector_of(const Bytes& plain, std::size_t track, std::size_t n) {
  return std::span(plain).subspan((track * kSectors + n) * kSector, kSector);
}

Bytes as_imd(const Bytes& plain) {
  constexpr std::string_view kStart = "IMD 1.18: 01/01/2026 00:00:00\r\n\x1A";
  Bytes out(kStart.begin(), kStart.end());
  for (std::size_t track = 0; track < std::size_t{kCylinders} * kSides; ++track) {
    out.insert(out.end(), {5, static_cast<std::uint8_t>(track / 2), static_cast<std::uint8_t>(track % 2), kSectors, 2});
    for (std::uint8_t n = 1; n <= kSectors; ++n) {
      out.push_back(n);
    }
    for (std::size_t n = 0; n < kSectors; ++n) {
      const auto data = sector_of(plain, track, n);
      const bool one = std::ranges::all_of(data, [&](std::uint8_t byte) { return byte == data[0]; });
      out.push_back(one ? 2 : 1);
      out.insert(out.end(), data.begin(), one ? data.begin() + 1 : data.end());
    }
  }
  return out;
}

Bytes as_fdi(const Bytes& plain) {
  constexpr std::size_t kTracks = std::size_t{kCylinders} * kSides, kEntry = 7;
  Bytes out = {'F', 'D', 'I', 0};
  put16(out, kCylinders);
  put16(out, kSides);
  put16(out, 14); // the comment, of which there is none
  put16(out, 14 + kTracks * (kEntry + kSectors * kEntry));
  put16(out, 0);
  for (std::size_t track = 0; track < kTracks; ++track) {
    put16(out, track * kSectors * kSector);
    put16(out, track * kSectors * kSector >> 16U);
    out.insert(out.end(), {0, 0, kSectors});
    for (std::uint8_t n = 0; n < kSectors; ++n) {
      out.insert(out.end(), {static_cast<std::uint8_t>(track / 2), static_cast<std::uint8_t>(track % 2),
                             static_cast<std::uint8_t>(n + 1), 2, 4});
      put16(out, n * kSector);
    }
  }
  out.insert(out.end(), plain.begin(), plain.end());
  return out;
}

Bytes as_format(std::string_view id, const Bytes& plain) {
  const auto targets = media::targets();
  const auto it = std::ranges::find(targets, id, &media::Target::id);
  REQUIRE(it != targets.end());
  return media::convert(media::open_medium(plain, "a.img"), *it).image;
}

void check(const Bytes& image, const std::string& name) {
  INFO(name);
  const auto medium = media::open_medium(image, name);
  REQUIRE(medium.format() != nullptr);
  REQUIRE_FALSE(medium.volumes.empty());
  media::ImageEdit edit(medium);
  REQUIRE(edit.can_change(0));
  const Bytes large = letters(100'000);
  CHECK(edit.add(0, "", {"LARGE.BIN", large, {}, {}}) == "LARGE.BIN");
  const auto changed = media::open_medium(edit.image(), name); // which has compared every sector itself
  CHECK(changed.format()->id == medium.format()->id);
  const auto file = media::find_file(*changed.volumes[0].files, "LARGE.BIN");
  REQUIRE(file);
  CHECK(changed.volumes[0].files->read(*file).bytes == large);
  edit.remove(0, "LARGE.BIN");
  CHECK_FALSE(media::find_file(*media::open_medium(edit.image(), name).volumes[0].files, "LARGE.BIN"));
}

} // namespace

TEST_CASE("Media edit: files go onto disks that are recorded track by track", "[media][edit]") {
  const Bytes plain = media::make_blank(*media::find_blank("pc-720"), {});
  REQUIRE(plain.size() == std::size_t{kCylinders} * kSides * kSectors * kSector);
  check(as_imd(plain), "a.imd");
  check(as_fdi(plain), "a.fdi");
  check(as_format("d88", plain), "a.d88");
}

TEST_CASE("Media edit: a file change stays in HFE", "[media][edit]") {
  media::ImageEdit plain(media::open_medium(media::make_blank(*media::find_blank("pc-720"), {}), "plain.img"));
  CHECK(plain.add(0, "", {"OLD.TXT", {1, 2, 3}, {}, {}}) == "OLD.TXT");

  const auto hfe = as_format("hfe", plain.image());
  media::ImageEdit edit(media::open_medium(hfe, "disk.hfe"));
  REQUIRE(edit.can_change(0));
  CHECK(edit.add(0, "", {"NEW.TXT", std::vector<std::uint8_t>(100'000, 7), {}, {}}) == "NEW.TXT");

  const auto changed = media::open_medium(edit.image(), "disk.hfe");
  REQUIRE(changed.format() != nullptr);
  CHECK(changed.format()->id == "hfe");
  REQUIRE(changed.volumes.size() == 1);
  const auto old = media::find_file(*changed.volumes[0].files, "OLD.TXT");
  REQUIRE(old);
  CHECK(changed.volumes[0].files->read(*old).bytes == Bytes({1, 2, 3}));
  const auto fresh = media::find_file(*changed.volumes[0].files, "NEW.TXT");
  REQUIRE(fresh);
  CHECK(changed.volumes[0].files->read(*fresh).bytes == std::vector<std::uint8_t>(100'000, 7));
}

TEST_CASE("Media edit: an unreadable HFE sector is not changed", "[media][edit]") {
  const Bytes plain = media::make_blank(*media::find_blank("pc-720"), {});
  auto hfe = as_format("hfe", plain);
  auto flux = devices::flux_from_hfe(hfe);
  const auto track = flux.track(0, 0);
  REQUIRE(track);
  devices::WeakBitRng rng(1);
  auto sectors = devices::mfm_format::to_track_sectors(*track, rng);
  REQUIRE_FALSE(sectors.empty());
  sectors.front().data_crc_error = true;
  flux.set_track(0, 0, devices::mfm_format::build_standard_track(sectors));
  hfe = devices::hfe_from_flux(flux);
  CHECK_THROWS(media::ImageEdit(media::open_medium(hfe, "damaged.hfe")));
}
