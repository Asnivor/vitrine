// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> sectors(int cylinders, int heads) {
  std::vector<std::uint8_t> data(static_cast<std::size_t>(cylinders * heads * 18 * 256));
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>((i / 256) ^ (i & 0xff));
  }
  return data;
}

std::vector<std::uint8_t> sector(const FluxDisk& disk, int cylinder, int head, int number) {
  if (!disk.track(cylinder, head)) {
    return {};
  }
  WeakBitRng rng;
  for (const auto& sector : mfm_format::decode_sectors(*disk.track(cylinder, head), rng)) {
    if (sector.r == number) {
      return sector.data;
    }
  }
  return {};
}

} // namespace

TEST_CASE("JVC/VDK: VDK header names geometry and sectors", "[jvc_vdk][floppy]") {
  auto body = sectors(40, 2);
  std::vector<std::uint8_t> vdk = {'d', 'k', 12, 0, 0x10, 0x10, 'X', 0, 40, 2, 1, 0};
  vdk.insert(vdk.end(), body.begin(), body.end());
  REQUIRE(is_vdk(vdk));
  const auto disk = flux_from_vdk(vdk);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 2);
  CHECK(disk.write_protected);
  const auto found = sector(disk, 3, 1, 5);
  REQUIRE(found.size() == 256);
  CHECK(std::equal(found.begin(), found.end(),
                   body.begin() + static_cast<std::ptrdiff_t>((3 * 2 + 1) * 18 * 256 + 4 * 256)));
  const auto back = vdk_from_flux(disk);
  REQUIRE(back.size() == vdk.size());
  CHECK(std::equal(back.begin() + 12, back.end(), body.begin()));
}

TEST_CASE("JVC/VDK: headerless JVC uses 80 single-sided tracks or DragonDOS 40 double-sided tracks",
          "[jvc_vdk][floppy]") {
  auto single = sectors(80, 1);
  REQUIRE(is_jvc_size(single));
  auto disk = flux_from_jvc(single);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 1);
  CHECK(jvc_from_flux(disk) == single);

  auto double_sided = sectors(40, 2);
  const std::size_t directory = 20 * 36 * 256;
  double_sided[directory + 0xfc] = 40;
  double_sided[directory + 0xfd] = 36;
  disk = flux_from_jvc(double_sided);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 2);
  CHECK(sector(disk, 20, 0, 1).size() == 256);
}

TEST_CASE("JVC/VDK: JVC headers and writer round trips", "[jvc_vdk][floppy]") {
  auto body = sectors(35, 2);
  std::vector<std::uint8_t> jvc = {18, 2};
  jvc.insert(jvc.end(), body.begin(), body.end());
  REQUIRE(is_jvc_size(jvc));
  const auto disk = flux_from_jvc(jvc);
  CHECK(disk.cylinders() == 35);
  CHECK(disk.sides() == 2);
  CHECK(jvc_from_flux(disk) == jvc);

  auto default_disk = flux_from_jvc(sectors(40, 1));
  const auto headerless = jvc_from_flux(default_disk);
  CHECK(headerless.size() == 40u * 18u * 256u);
  CHECK(headerless.front() == sectors(40, 1).front());
}

TEST_CASE("JVC/VDK: damaged signatures, headers and sizes are rejected", "[jvc_vdk][floppy]") {
  CHECK_FALSE(is_vdk(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(flux_from_vdk(std::vector<std::uint8_t>{'d', 'k'}), DiskFormatError);

  std::vector<std::uint8_t> compressed = {'d', 'k', 12, 0, 0, 0, 0, 0, 40, 1, 0, 1};
  compressed.insert(compressed.end(), 40 * 18 * 256, 0);
  CHECK_THROWS_AS(flux_from_vdk(compressed), DiskFormatError);

  CHECK_FALSE(is_jvc_size(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(flux_from_jvc(std::vector<std::uint8_t>{}), DiskFormatError);
}

TEST_CASE("JVC/VDK: VDK prefixes through the header are refused or use zero sectors", "[jvc_vdk][floppy][damage]") {
  std::vector<std::uint8_t> valid = {'d', 'k', 12, 0, 0x10, 0x10, 'X', 0, 40, 1, 0, 0};
  valid.insert(valid.end(), 40 * 18 * 256, 0);

  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> prefix(valid.begin(), valid.begin() + static_cast<std::ptrdiff_t>(length));
    if (length < 12) {
      CHECK_FALSE(is_vdk(prefix));
      CHECK_THROWS_AS(flux_from_vdk(prefix), DiskFormatError);
    } else {
      REQUIRE(is_vdk(prefix));
      const auto disk = flux_from_vdk(prefix);
      CHECK(disk.cylinders() == 40);
      CHECK(disk.sides() == 1);
    }
  }
}

TEST_CASE("JVC/VDK: VDK and JVC all-FF, all-zero and empty images stay safe", "[jvc_vdk][floppy][damage]") {
  const std::vector<std::uint8_t> all_ff_vdk(static_cast<std::size_t>(12 + 40 * 18 * 256), 0xFF);
  CHECK_FALSE(is_vdk(all_ff_vdk));
  CHECK_THROWS_AS(flux_from_vdk(all_ff_vdk), DiskFormatError);

  const std::vector<std::uint8_t> all_zero_vdk(static_cast<std::size_t>(12 + 40 * 18 * 256), 0);
  CHECK_FALSE(is_vdk(all_zero_vdk));
  CHECK_THROWS_AS(flux_from_vdk(all_zero_vdk), DiskFormatError);

  const std::vector<std::uint8_t> all_ff_jvc(8192, 0xFF);
  REQUIRE(is_jvc_size(all_ff_jvc));
  const auto ff_disk = flux_from_jvc(all_ff_jvc);
  CHECK(ff_disk.cylinders() == 2);
  CHECK(ff_disk.sides() == 1);

  const std::vector<std::uint8_t> all_zero_jvc(8192, 0);
  REQUIRE(is_jvc_size(all_zero_jvc));
  const auto zero_disk = flux_from_jvc(all_zero_jvc);
  CHECK(zero_disk.cylinders() == 2);
  CHECK(zero_disk.sides() == 1);

  CHECK_FALSE(is_vdk(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_jvc_size(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(flux_from_vdk(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(flux_from_jvc(std::vector<std::uint8_t>{}), DiskFormatError);
}

TEST_CASE("JVC/VDK: VDK extreme counts, offsets and zero cylinders are rejected or bounded",
          "[jvc_vdk][floppy][damage]") {
  std::vector<std::uint8_t> zero_cylinders = {'d', 'k', 12, 0, 0, 0, 'X', 0, 0, 1, 0, 0};
  CHECK(is_vdk(zero_cylinders));
  CHECK_THROWS_AS(flux_from_vdk(zero_cylinders), DiskFormatError);

  std::vector<std::uint8_t> many_cylinders = {'d', 'k', 12, 0, 0, 0, 'X', 0, 255, 1, 0, 0};
  REQUIRE(is_vdk(many_cylinders));
  const auto disk = flux_from_vdk(many_cylinders);
  CHECK(disk.cylinders() == 255);
  CHECK(disk.sides() == 1);

  std::vector<std::uint8_t> too_many_heads = {'d', 'k', 12, 0, 0, 0, 'X', 0, 40, 255, 0, 0};
  CHECK(is_vdk(too_many_heads));
  CHECK_THROWS_AS(flux_from_vdk(too_many_heads), DiskFormatError);

  std::vector<std::uint8_t> huge_header = {'d', 'k', 255, 255, 0, 0, 'X', 0, 40, 1, 0, 0};
  CHECK(is_vdk(huge_header));
  CHECK_THROWS_AS(flux_from_vdk(huge_header), DiskFormatError);

  std::vector<std::uint8_t> compressed = {'d', 'k', 12, 0, 0, 0, 'X', 0, 40, 1, 0, 1};
  CHECK(is_vdk(compressed));
  CHECK_THROWS_AS(flux_from_vdk(compressed), DiskFormatError);
}

TEST_CASE("JVC/VDK: JVC extreme sector, side and size fields are bounded", "[jvc_vdk][floppy][damage]") {
  std::vector<std::uint8_t> zero_sectors = {0, 2, 3, 255, 1};
  zero_sectors.insert(zero_sectors.end(), 4608, 0);
  CHECK_FALSE(is_jvc_size(zero_sectors));
  CHECK_THROWS_AS(flux_from_jvc(zero_sectors), DiskFormatError);

  std::vector<std::uint8_t> zero_heads = {18, 0, 3, 255, 1};
  zero_heads.insert(zero_heads.end(), 4608, 0);
  CHECK(is_jvc_size(zero_heads));
  CHECK_THROWS_AS(flux_from_jvc(zero_heads), DiskFormatError);

  std::vector<std::uint8_t> many_sectors = {255, 2, 3, 255, 1};
  many_sectors.insert(many_sectors.end(), 4608, 0);
  REQUIRE(is_jvc_size(many_sectors));
  const auto disk = flux_from_jvc(many_sectors);
  CHECK(disk.cylinders() == 1);
  CHECK(disk.sides() == 2);
}

TEST_CASE("JVC/VDK: an OS-9 disk without a header says how many sides it has", "[jvc_vdk][floppy]") {
  constexpr std::size_t kSize = 40 * 2 * 18 * 256;
  std::vector<std::uint8_t> image(kSize, 0);
  image[1] = kSize / 256 >> 8;
  image[2] = kSize / 256 & 0xFF;
  image[3] = 18;
  image[0x12] = 18;
  CHECK(flux_from_jvc(image).sides() == 1);
  image[0x10] = 3;
  const auto disk = flux_from_jvc(image);
  CHECK(disk.sides() == 2);
  CHECK(disk.cylinders() == 40);
}

} // namespace vitrine::devices
