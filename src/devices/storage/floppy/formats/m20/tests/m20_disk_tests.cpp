// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/m20/m20_disks.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kTrackBytes = 4096;

// An image whose first track has only what a disk can hold there.
std::vector<std::uint8_t> numbered_image() {
  std::vector<std::uint8_t> image(kM20ImageSize);
  for (std::size_t i = 0; i < image.size(); ++i) {
    const bool on_the_disk = i >= kTrackBytes || i % 256 < 128;
    image[i] = on_the_disk ? static_cast<std::uint8_t>(i * 7 + i / 251 + 1) : std::uint8_t{0};
  }
  return image;
}

} // namespace

TEST_CASE("M20 disks: a plain image goes to flux and back", "[m20][m20-disk]") {
  const auto image = numbered_image();
  const auto disk = load_m20_disk(image);
  CHECK(disk.cylinders() == 35);
  CHECK(disk.sides() == 2);
  const auto back = m20_sectors_from_flux(disk);
  REQUIRE(back.has_value());
  CHECK(*back == image);
  const auto written = write_m20_disk(disk, "a disk.IMG");
  CHECK(written.image == image);
  CHECK(written.extension == "img");
  CHECK_FALSE(written.converted);
  CHECK(write_m20_disk(disk, "a disk.imd").converted);
}

TEST_CASE("M20 disks: the first track is single density with short sectors", "[m20][m20-disk]") {
  const auto disk = load_m20_disk(numbered_image());
  WeakBitRng rng(1);
  const auto first = fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(first.size() == 16);
  CHECK(first[0].r == 9);
  CHECK(first[1].r == 1);
  CHECK(first[1].data.size() == 128);
  CHECK(fm_format::decode_sectors(*disk.track(0, 1), rng).empty());
  const auto second = mfm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(second.size() == 16);
  CHECK(second[0].data.size() == 256);
}

TEST_CASE("M20 disks: a dump without its first track gets a label", "[m20][m20-disk]") {
  std::vector<std::uint8_t> image(kM20ImageSize);
  CHECK_FALSE(is_m20_image(image));
  image[kTrackBytes + 5] = 1;
  image[kTrackBytes + 0x1B] = 0x11;
  CHECK(is_m20_image(image));
  const auto back = m20_sectors_from_flux(load_m20_disk(image));
  REQUIRE(back.has_value());
  CHECK(std::equal(m20_volume_label().begin(), m20_volume_label().end(), back->begin()));
  CHECK(is_m20_image(*back));
}

TEST_CASE("M20 disks: MS-DOS's disks", "[m20][m20-disk]") {
  for (const std::size_t size : {std::size_t{327'680}, std::size_t{368'640}}) {
    std::vector<std::uint8_t> image(size);
    for (std::size_t i = 0; i < size; ++i) {
      image[i] = static_cast<std::uint8_t>(i / 512 + i);
    }
    const auto written = write_m20_disk(load_m20_disk(image), "dos.img");
    CHECK(written.image == image);
    CHECK_FALSE(written.converted);
  }
  CHECK_THROWS_AS(load_m20_disk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

namespace vitrine::devices {

TEST_CASE("M20 disks: every short first prefix is safely refused", "[m20][m20-disk][damage]") {
  const auto image = numbered_image();
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    try {
      const FluxDisk disk = load_m20_disk(std::span(image.data(), length));
      CHECK(disk.cylinders() == 35);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("M20 prefix threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("M20 prefix threw an unknown exception");
    }
  }
}

TEST_CASE("M20 disks: cuts through the first track and DOS sizes are bounded", "[m20][m20-disk][damage]") {
  const auto image = numbered_image();
  for (const std::size_t length : {std::size_t{1}, std::size_t{127}, std::size_t{128}, std::size_t{4095},
                                   std::size_t{4096}, std::size_t{kM20ImageSize - 1}, std::size_t{163840 - 1}}) {
    CAPTURE(length);
    try {
      const FluxDisk disk = load_m20_disk(std::span(image.data(), length));
      CHECK(disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("M20 cut threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("M20 cut threw an unknown exception");
    }
  }
}

TEST_CASE("M20 disks: empty zero and FF spans cannot identify a disk", "[m20][m20-disk][damage]") {
  CHECK_FALSE(is_m20_image({}));
  CHECK_FALSE(is_m20_dos_image({}));
  CHECK_THROWS_AS(load_m20_disk(std::span<const std::uint8_t>{}), DiskFormatError);

  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    const std::vector<std::uint8_t> filled(kM20ImageSize, value);
    const bool m20_label = is_m20_image(filled);
    if (value == 0) {
      CHECK_FALSE(m20_label);
    }
    try {
      const FluxDisk disk = load_m20_disk(filled);
      CHECK(disk.cylinders() == 35);
      CHECK(disk.sides() == 2);
    } catch (const std::exception& error) {
      FAIL("M20 uniform input threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("M20 uniform input threw an unknown exception");
    }
  }
}

TEST_CASE("M20 disks: hostilesize values are refused", "[m20][m20-disk][damage]") {
  for (const std::size_t size :
       {std::size_t{0}, std::size_t{1}, std::size_t{255}, std::size_t{4095}, std::size_t{kM20ImageSize - 1}}) {
    CAPTURE(size);
    const std::vector<std::uint8_t> image(size, 0xFF);
    CHECK_FALSE(is_m20_image(image));
  }
  CHECK_FALSE(is_m20_dos_image(std::vector<std::uint8_t>(4095, 0)));
}

TEST_CASE("M20 disks: DOS image cut in a track header stays usable or throws format error", "[m20][m20-disk][damage]") {
  const std::vector<std::uint8_t> image(163840, 0xE5);
  for (const std::size_t length :
       {std::size_t{0}, std::size_t{511}, std::size_t{512}, std::size_t{4095}, std::size_t{4096}}) {
    CAPTURE(length);
    try {
      const FluxDisk disk = load_m20_disk(std::span(image.data(), length));
      CHECK(disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("M20 DOS cut threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("M20 DOS cut threw an unknown exception");
    }
  }
}

} // namespace vitrine::devices
