// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> jv1_sample(int tracks = 35) {
  std::vector<std::uint8_t> image(static_cast<std::size_t>(tracks) * 10 * 256, 0);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i + 3); // a DMK begins with 00 or FF
  }
  return image;
}

std::vector<std::uint8_t> jv3_sample() {
  constexpr std::size_t kHeader = 2901 * 3 + 1;
  std::vector<std::uint8_t> image(kHeader + 256 + 256, 0);
  image[0] = 0;
  image[1] = 1;
  image[2] = 0x80;
  image[3] = 0;
  image[4] = 2;
  image[5] = 0xA0;
  image[6] = 0xFF;
  image[7] = 0xFF;
  image[8] = 0;
  for (std::size_t i = 9; i < 2901 * 3; i += 3) {
    image[i] = 0xFF;
  }
  image[kHeader] = 0x11;
  image[kHeader + 255] = 0x22;
  image[kHeader + 256] = 0x33;
  image.back() = 0x44;
  return image;
}

} // namespace

TEST_CASE("TRS-80 JV1 uses 256-byte sectors and its directory mark", "[trs80]") {
  for (const int tracks : {35, 40, 80}) {
    const auto image = jv1_sample(tracks);
    const auto disk = load_trs80_disk(image, "disk.jv1", true);
    CHECK(disk.cylinders() == tracks);
    CHECK(disk.sides() == 1);
    REQUIRE(disk.track(17, 0) != nullptr);
  }

  const auto disk = load_trs80_disk(jv1_sample(), "disk.jv1", true);
  WeakBitRng rng;
  const auto directory = fm_format::decode_sectors(*disk.track(17, 0), rng);
  REQUIRE(directory.size() == 10);
  CHECK(directory.front().r == 0);
  CHECK(directory.front().n == 1);
  CHECK(directory.front().data.size() == 256);
  CHECK(directory.front().deleted);
  CHECK(directory.back().data.back() == static_cast<std::uint8_t>((17 * 10 + 9) * 256 + 255 + 3));
}

TEST_CASE("TRS-80 JV3 descriptor table chooses sectors and flags", "[trs80]") {
  const auto image = jv3_sample();
  REQUIRE(is_jv3(image));
  const auto disk = load_trs80_disk(image, "disk.jv3");
  CHECK(disk.cylinders() == 1);
  CHECK(disk.sides() == 1);
  const auto track = disk.track(0, 0);
  REQUIRE(track != nullptr);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 2);
  CHECK(sectors[0].r == 1);
  CHECK(sectors[0].n == 1);
  CHECK(sectors[0].data.size() == 256);
  CHECK(sectors[1].r == 2);
}

TEST_CASE("TRS-80 DMK header is recognised and JV1 writes back", "[trs80]") {
  std::vector<std::uint8_t> dmk(16 + 256, 0);
  dmk[0] = 0;
  dmk[1] = 1;
  dmk[2] = 0;
  dmk[3] = 1;
  dmk[4] = 0x10;
  REQUIRE(is_dmk(dmk));
  const auto disk = load_trs80_disk(dmk, "disk.dmk");
  CHECK(disk.cylinders() == 1);
  CHECK(disk.sides() == 1);

  const auto source = load_trs80_disk(jv1_sample(35), "disk.jv1");
  const auto written = trs80_disk_from_flux(source, "disk.jv1");
  CHECK(written.extension == "jv1");
  CHECK(written.image.size() == 35 * 10 * 256);
  CHECK(written.image.front() == 3);
  CHECK(load_trs80_disk(written.image, "disk.jv1").cylinders() == 35);
}

TEST_CASE("TRS-80 malformed images are refused", "[trs80]") {
  CHECK_FALSE(is_jv3({}));
  CHECK_FALSE(is_dmk({}));
  CHECK_THROWS_AS(load_trs80_disk({}, "empty.bin"), DiskFormatError);

  auto cut = jv1_sample();
  cut.pop_back();
  CHECK_THROWS_AS(load_trs80_disk(cut, "cut.jv1"), DiskFormatError);

  auto bad_dmk = std::vector<std::uint8_t>(16 + 256, 0);
  bad_dmk[0] = 1;
  CHECK_FALSE(is_dmk(bad_dmk));
  CHECK_THROWS_AS(load_trs80_disk(bad_dmk, "bad.dmk"), DiskFormatError);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("TRS-80 JV1 geometry rejects sizes that are not whole tracks", "[trs80]") {
  for (const int tracks : {35, 40, 80}) {
    const auto image = jv1_sample(tracks);
    const auto disk = load_trs80_disk(image, "disk.jv1");
    CHECK(disk.cylinders() == tracks);
    CHECK(disk.sides() == 1);
  }

  auto cut = jv1_sample(35);
  cut.pop_back();
  CHECK_THROWS_AS(load_trs80_disk(cut, "cut.jv1"), DiskFormatError);

  auto extra = jv1_sample(35);
  extra.push_back(0);
  CHECK_THROWS_AS(load_trs80_disk(extra, "extra.jv1"), DiskFormatError);
}

} // namespace vitrine::devices
