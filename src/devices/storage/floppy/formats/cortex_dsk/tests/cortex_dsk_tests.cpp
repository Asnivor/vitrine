// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace {

std::vector<std::uint8_t> cortex(int cylinders, int sides, bool mfm) {
  const int sector_size = mfm ? 256 : 128;
  std::vector<std::uint8_t> image(static_cast<std::size_t>(cylinders * sides * 16 * sector_size));
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 29u + i / 256u) & 0xFFu);
  }
  for (const char c : std::string_view("CORTEX DISK")) {
    image.push_back(static_cast<std::uint8_t>(c));
  }
  image.push_back(0);
  image.push_back(static_cast<std::uint8_t>(cylinders));
  image.push_back(static_cast<std::uint8_t>(sides));
  image.push_back(mfm ? 2 : 1);
  image.push_back(0);
  return image;
}

} // namespace

namespace vitrine::devices {

TEST_CASE("Cortex FM and MFM trailers give their geometry", "[floppy][cortexdsk]") {
  const auto fm = cortex(40, 1, false);
  REQUIRE(has_cortex_trailer(fm));
  const auto fm_geometry = cortex_geometry(fm);
  REQUIRE(fm_geometry);
  CHECK(fm_geometry->cylinders == 40);
  CHECK(fm_geometry->sides == 1);
  CHECK_FALSE(fm_geometry->double_density);
  CHECK(fm_geometry->sector_size() == 128);

  const auto mfm = cortex(80, 2, true);
  REQUIRE(has_cortex_trailer(mfm));
  const auto mfm_geometry = cortex_geometry(mfm);
  REQUIRE(mfm_geometry);
  CHECK(mfm_geometry->cylinders == 80);
  CHECK(mfm_geometry->sides == 2);
  CHECK(mfm_geometry->double_density);
  CHECK(mfm_geometry->sector_size() == 256);
}

TEST_CASE("Cortex sectors survive a flux write and read-back", "[floppy][cortexdsk]") {
  for (const bool mfm : {false, true}) {
    const auto image = cortex(40, mfm ? 2 : 1, mfm);
    const auto disk = flux_from_cortex(image);
    CHECK(disk.cylinders() == 40);
    CHECK(disk.sides() == (mfm ? 2 : 1));
    const auto back = cortex_from_flux(disk);
    REQUIRE(back.size() >= 16);
    CHECK(back.front() == image.front());
    CHECK(back[back.size() - 16] == 'C');
    CHECK(has_cortex_trailer(back));
  }
}

TEST_CASE("Cortex plain sizes and damaged images", "[floppy][cortexdsk]") {
  std::vector<std::uint8_t> plain(40 * 1 * 16 * 128);
  const auto geometry = cortex_geometry(plain);
  REQUIRE(geometry);
  CHECK_FALSE(geometry->double_density);
  CHECK_THROWS_AS(flux_from_cortex(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(flux_from_cortex(std::vector<std::uint8_t>(1000)), DiskFormatError);

  auto bad_trailer = cortex(40, 1, false);
  bad_trailer[bad_trailer.size() - 16] = 'X';
  CHECK_FALSE(has_cortex_trailer(bad_trailer));
}

} // namespace vitrine::devices
