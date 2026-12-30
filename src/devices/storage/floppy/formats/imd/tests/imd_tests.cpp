// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string_view>
#include <utility>

using namespace vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

void add(Bytes& d, std::initializer_list<int> bytes) {
  for (const int b : bytes) {
    d.push_back(static_cast<std::uint8_t>(b));
  }
}
void fill(Bytes& d, std::size_t count, int value) { d.insert(d.end(), count, static_cast<std::uint8_t>(value)); }

} // namespace

TEST_CASE("ImageDisk: FM and MFM tracks, squeezed, deleted and damaged sectors", "[floppy][imd]") {
  constexpr std::string_view kText = "IMD 1.18: 01/01/2000 00:00:00\r\na test\r\n\x1A";
  Bytes d(kText.begin(), kText.end());
  add(d, {2, 0, 0, 18, 0}); // 250 kbit/s FM, cylinder 0, side 0: 18 sectors of 128 bytes
  for (int n = 1; n <= 18; ++n) {
    add(d, {n});
  }
  for (int n = 1; n <= 18; ++n) {
    add(d, {2, n}); // all of one byte
  }
  add(d, {5, 0, 0x81, 4, 1}); // MFM, side 1, with a map of cylinders: 4 sectors of 256
  add(d, {1, 3, 2, 4});
  add(d, {0, 0, 0, 77});
  add(d, {1});
  fill(d, 256, 0x11);
  add(d, {3}); // deleted
  fill(d, 256, 0x33);
  add(d, {5}); // a bad check
  fill(d, 256, 0x22);
  add(d, {0}); // no data at all

  REQUIRE(is_imd(d));
  CHECK(is_known_disk_image(d));
  const auto disk = load_disk_image(d);
  CHECK(disk.sides() == 2);
  WeakBitRng rng(1);
  const auto single = fm_format::decode_sector_locations(*disk.track(0, 0), rng);
  REQUIRE(single.size() == 18);
  CHECK(single[4].sector.r == 5);
  CHECK(single[4].sector.data == Bytes(128, 5));
  CHECK(disk.track(0, 0)->cell_count() == 100'000); // it fits a revolution
  const auto sectors = mfm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(sectors.size() == 3); // the one with no data is only a header, which the decoder doesn't list
  CHECK(sectors[1].r == 3);
  CHECK(sectors[1].deleted);
  CHECK(sectors[1].data == Bytes(256, 0x33));
  CHECK(sectors[0].data_crc_ok);
  CHECK_FALSE(sectors[2].data_crc_ok);
  CHECK(parse_imd(d)[1].sectors[3].no_data);
  CHECK(parse_imd(d)[1].sectors[3].c == 77);

  d.resize(d.size() - 200);
  CHECK_THROWS_AS(parse_imd(d), DiskFormatError);
}

TEST_CASE("ImageDisk: an 8-inch disk of both densities is written and read again", "[floppy][imd]") {
  FluxDisk disk;
  std::vector<TrackSector> sectors;
  for (int n = 1; n <= 26; ++n) {
    TrackSector s;
    s.r = static_cast<std::uint8_t>(n);
    s.data.assign(128, static_cast<std::uint8_t>(n));
    s.data[3] = 0xAA;
    s.deleted = n == 4;
    sectors.push_back(s);
  }
  disk.set_track(0, 0, build_fitting_track(sectors, true, true));
  sectors.resize(16);
  for (auto& s : sectors) {
    s.c = 1;
    s.n = 2;
    s.data.assign(512, s.r);
    s.data_crc_error = s.r == 7;
  }
  disk.set_track(1, 0, build_fitting_track(sectors, false, true));

  const auto written = write_disk_image(disk, "work.imd", "imd");
  REQUIRE(written.has_value());
  CHECK(written->extension == "imd");
  CHECK_FALSE(written->converted);
  CHECK(holds_the_disk(flux_from_imd(written->image), disk));
  const auto tracks = parse_imd(written->image);
  REQUIRE(tracks.size() == 2);
  CHECK(tracks[0].fm);
  CHECK(tracks[0].high_density);
  CHECK(tracks[0].sectors[3].deleted);
  CHECK_FALSE(tracks[1].fm);
  CHECK(tracks[1].high_density);
  CHECK(tracks[1].sectors[6].data_crc_error);
}

TEST_CASE("ImageDisk: an 8-inch track of 500 kbit/s has the cells of a turn at 360 rpm", "[floppy][imd]") {
  for (const auto& [count, size] : {std::pair{26, 0}, std::pair{15, 1}, std::pair{8, 2}}) {
    std::vector<TrackSector> sectors(static_cast<std::size_t>(count));
    for (auto& s : sectors) {
      s.n = static_cast<std::uint8_t>(size);
    }
    const auto cells = build_fitting_track(sectors, true, true)->cell_count();
    CHECK(cells > 150'000);
    CHECK(cells <= 166'667);
  }
}

namespace vitrine::devices {

TEST_CASE("ImageDisk damage: every short prefix is a format error or a usable result", "[floppy][imd][damage]") {
  constexpr std::string_view kText = "IMD 1.18: 01/01/2000 00:00:00\r\n\x1A";
  Bytes image(kText.begin(), kText.end());
  add(image, {2, 0, 0, 1, 0, 1, 2, 'A'});

  REQUIRE(is_imd(image));
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const auto prefix = std::span(image).first(length);
    if (!is_imd(prefix)) {
      CHECK_THROWS_AS(parse_imd(prefix), DiskFormatError);
      continue;
    }
    try {
      const auto tracks = parse_imd(prefix);
      CHECK(tracks.size() <= 1);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL(error.what());
    }
  }
}

TEST_CASE("ImageDisk damage: empty, FF and 00 inputs are rejected", "[floppy][imd][damage]") {
  const Bytes empty;
  const Bytes all_ff(64, 0xFF);
  const Bytes all_zero(64, 0);

  CHECK_FALSE(is_imd(empty));
  CHECK_FALSE(is_imd(all_ff));
  CHECK_FALSE(is_imd(all_zero));
  CHECK_THROWS_AS(parse_imd(empty), DiskFormatError);
  CHECK_THROWS_AS(parse_imd(all_ff), DiskFormatError);
  CHECK_THROWS_AS(parse_imd(all_zero), DiskFormatError);
}

TEST_CASE("ImageDisk damage: count and sector length extremes stay bounded", "[floppy][imd][damage]") {
  constexpr std::string_view kText = "IMD 1.18: 01/01/2000 00:00:00\r\n\x1A";

  Bytes many(kText.begin(), kText.end());
  add(many, {2, 0, 0, 255, 0});
  fill(many, 255, 1);
  fill(many, 255, 0);
  const auto tracks = parse_imd(many);
  REQUIRE(tracks.size() == 1);
  CHECK(tracks[0].sectors.size() == 255);

  Bytes mapped(kText.begin(), kText.end());
  add(mapped, {2, 0, 0, 1, 0xFF, 1, 0xFF, 0xFF, 0});
  const auto mapped_tracks = parse_imd(mapped);
  REQUIRE(mapped_tracks.size() == 1);
  REQUIRE(mapped_tracks[0].sectors.size() == 1);
  CHECK(mapped_tracks[0].sectors[0].no_data);
  CHECK(mapped_tracks[0].sectors[0].n == 7);
}

TEST_CASE("ImageDisk damage: cut sector data throws only DiskFormatError", "[floppy][imd][damage]") {
  constexpr std::string_view kText = "IMD 1.18: 01/01/2000 00:00:00\r\n\x1A";
  Bytes image(kText.begin(), kText.end());
  add(image, {2, 0, 0, 1, 2, 1, 1});
  fill(image, 512, 0x5A);

  for (std::size_t length = 0; length <= 64 && length < image.size(); ++length) {
    try {
      const auto tracks = parse_imd(std::span(image).first(length));
      CHECK((tracks.empty() || tracks.size() == 1));
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL(error.what());
    }
  }
  CHECK_THROWS_AS(parse_imd(std::span(image).first(image.size() - 1)), DiskFormatError);
}

} // namespace vitrine::devices
