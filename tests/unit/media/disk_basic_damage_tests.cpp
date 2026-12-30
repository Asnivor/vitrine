// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace media = vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kTableSector = 307;
constexpr std::size_t kDirectorySector = 308;
constexpr std::size_t kDirectory = kDirectorySector * kSector;
constexpr std::size_t kTable = kTableSector * kSector;

Bytes coco_image() {
  const auto* blank = media::find_blank("coco");
  REQUIRE(blank != nullptr);
  return media::make_blank(*blank, {});
}

void put_disk_basic_file(Bytes& image, std::uint8_t block, std::uint8_t last_sector_count = 1) {
  REQUIRE(image.size() >= kDirectory + 32);
  for (std::size_t i = kDirectory; i < kDirectory + 32; ++i) {
    image[i] = 0;
  }
  image[kDirectory] = 'G';
  image[kDirectory + 1] = 'A';
  image[kDirectory + 2] = 'M';
  image[kDirectory + 3] = 'E';
  for (std::size_t i = kDirectory + 4; i < kDirectory + 11; ++i) {
    image[i] = ' ';
  }
  image[kDirectory + 11] = 3;
  image[kDirectory + 12] = 0;
  image[kDirectory + 13] = block;
  image[kDirectory + 14] = 0;
  image[kDirectory + 15] = last_sector_count;
  image[kTable + block] = static_cast<std::uint8_t>(0xC0 + last_sector_count);
}

void check_reader(media::FilingSystem& files) {
  const auto free = files.free_bytes();
  CHECK((free.has_value() == false || *free <= 1024u * 1024u * 1024u));
  const auto list = files.list();
  for (const auto& file : list) {
    REQUIRE(file.size <= 1024u * 1024u * 1024u);
    try {
      const auto data = files.read(file);
      CHECK(data.bytes.size() <= 1024u * 1024u * 1024u);
      CHECK((data.whole() || !data.bad.empty() || !data.problem.empty()));
    } catch (const std::runtime_error&) {
    }
  }
}

} // namespace

TEST_CASE("Disk BASIC: a directory cut short gives no usable volume", "[media][damage]") {
  auto image = coco_image();
  image.resize(kDirectorySector * kSector);
  const auto medium = media::open_medium(image, "damage.dsk");
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("Disk BASIC: a block map cut short gives no usable volume", "[media][damage]") {
  auto image = coco_image();
  image.resize(kTable + 64);
  const auto medium = media::open_medium(image, "damage.dsk");
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("Disk BASIC: a block chain that points to itself has no end", "[media][damage]") {
  auto image = coco_image();
  put_disk_basic_file(image, 0);
  image[kTable] = 0;
  const auto medium = media::open_medium(image, "damage.dsk");
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("Disk BASIC: a block chain past the last block has no end", "[media][damage]") {
  auto image = coco_image();
  put_disk_basic_file(image, 0);
  image[kTable] = 68;
  const auto medium = media::open_medium(image, "damage.dsk");
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("Disk BASIC: control, empty and filled directory names do not crash", "[media][damage]") {
  for (const std::uint8_t fill : {std::uint8_t{0x01}, std::uint8_t{0x20}, std::uint8_t{0xFF}, std::uint8_t{0x00}}) {
    auto image = coco_image();
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kDirectory), kDirectorySector == 308 ? 9 * kSector : 32,
                fill);
    if (fill == 0x01 || fill == 0x20) {
      put_disk_basic_file(image, 0);
      for (std::size_t i = kDirectory; i < kDirectory + 8; ++i) {
        image[i] = fill;
      }
    }
    const auto medium = media::open_medium(image, "damage.dsk");
    if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
      check_reader(*medium.volumes[0].files);
    }
  }
}

TEST_CASE("Disk BASIC: largest block and length values stay bounded", "[media][damage]") {
  auto image = coco_image();
  put_disk_basic_file(image, 67);
  image[kDirectory + 13] = 0xFF;
  image[kDirectory + 14] = 0xFF;
  image[kDirectory + 15] = 0xFF;
  const auto medium = media::open_medium(image, "damage.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
    check_reader(*medium.volumes[0].files);
  } else {
    SUCCEED("the largest directory values are not accepted");
  }
}

TEST_CASE("Disk BASIC: zero sector geometry fields give no volume", "[media][damage]") {
  const auto image = coco_image();
  media::FluxLayout layout;
  layout.sector_size = 0;
  layout.sectors = 0;
  auto source = std::make_shared<media::MemorySource>(image);
  CHECK(media::open_disk_basic(source, layout) == nullptr);
}
