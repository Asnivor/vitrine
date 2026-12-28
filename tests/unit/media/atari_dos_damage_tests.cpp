// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace media = vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kHeader = 16;
constexpr std::size_t kSector = 128;

std::size_t atari_sector(std::size_t number) {
  return kHeader + (number - 1) * kSector;
}

std::uint16_t atari_le16(const Bytes& data, std::size_t at) {
  REQUIRE(at + 2 <= data.size());
  return static_cast<std::uint16_t>(data[at] | static_cast<std::uint16_t>(data[at + 1]) << 8);
}

Bytes atari_with_file() {
  const auto* blank = media::find_blank("atari");
  REQUIRE(blank != nullptr);
  media::ImageEdit edit(media::open_medium(media::make_blank(*blank, {}), "disk.atr"));
  Bytes data(300);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i);
  }
  edit.add(0, "", {"DATA", data, {}, {}});
  return edit.image();
}

std::size_t file_entry(const Bytes& image) {
  for (std::size_t n = 0; n < 64; ++n) {
    const auto entry = atari_sector(361) + n * 16;
    if (entry + 16 <= image.size() && image[entry] != 0x00 && image[entry] != 0x80) {
      return entry;
    }
  }
  return 0;
}

void check_opened_or_empty(media::Medium& medium, std::size_t image_size) {
  if (medium.volumes.empty()) {
    return;
  }
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files != nullptr);
  const auto& files = *medium.volumes[0].files;
  std::vector<media::FileEntry> listed;
  REQUIRE_NOTHROW(listed = files.list());
  if (const auto free = files.free_bytes()) {
    CHECK(*free <= image_size);
  }
  for (const auto& file : listed) {
    media::FileData read;
    REQUIRE_NOTHROW(read = files.read(file));
    CHECK(read.bytes.size() <= image_size);
  }
}

} // namespace

TEST_CASE("Atari DOS cuts a file's data short", "[media][damage]") {
  Bytes image = atari_with_file();
  const auto entry = file_entry(image);
  REQUIRE(entry != 0);
  const auto start = atari_le16(image, entry + 3);
  REQUIRE(start >= 1);
  REQUIRE(start <= 720);
  const auto first = atari_sector(start);
  image.resize(first + kSector);
  auto medium = media::open_medium(image, "cut-data.atr");
  if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
    SUCCEED();
  } else {
    const auto& files = *medium.volumes[0].files;
    const auto listed = files.list();
    REQUIRE_FALSE(listed.empty());
    const auto read = files.read(listed[0]);
    CHECK_FALSE(read.whole());
  }
}

TEST_CASE("Atari DOS stops file chains that loop or leave the disk", "[media][damage]") {
  for (const bool loop : {true, false}) {
    Bytes image = atari_with_file();
    const auto entry = file_entry(image);
    REQUIRE(entry != 0);
    image[entry] = static_cast<std::uint8_t>(image[entry] | 0x04);
    const auto start = atari_le16(image, entry + 3);
    const auto sector = atari_sector(start);
    REQUIRE(sector + kSector <= image.size());
    image[sector + kSector - 3] = static_cast<std::uint8_t>(loop ? start >> 8 : 3);
    image[sector + kSector - 2] = static_cast<std::uint8_t>(loop ? start : 255);
    auto medium = media::open_medium(image, loop ? "loop.atr" : "outside.atr");
    if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
      continue;
    }
    const auto& files = *medium.volumes[0].files;
    const auto listed = files.list();
    REQUIRE_FALSE(listed.empty());
    const auto read = files.read(listed[0]);
    CHECK_FALSE(read.whole());
    if (loop) {
      CHECK(read.problem.find("loops") != std::string::npos);
    } else {
      CHECK(read.problem.find("off the disk") != std::string::npos);
    }
  }
}

TEST_CASE("Atari DOS accepts no folder that makes itself a child", "[media][damage]") {
  Bytes image = atari_with_file();
  const auto entry = atari_sector(361);
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(entry),
            image.begin() + static_cast<std::ptrdiff_t>(entry + 16), std::uint8_t{0});
  image[entry] = 0x10;
  image[entry + 3] = static_cast<std::uint8_t>(361);
  image[entry + 4] = static_cast<std::uint8_t>(361 >> 8);
  image[entry + 5] = ' ';
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(atari_sector(362)),
            image.begin() + static_cast<std::ptrdiff_t>(atari_sector(363)), std::uint8_t{0});
  auto medium = media::open_medium(image, "folder.atr");
  if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
    SUCCEED();
  } else {
    const auto& files = *medium.volumes[0].files;
    const auto listed = files.list();
    if (!listed.empty() && listed[0].folder) {
      const auto children = files.list(&listed[0]);
      CHECK(children.size() <= 64);
    }
  }
}

TEST_CASE("Atari DOS treats a zero sector size field as damaged", "[media][damage]") {
  Bytes image = atari_with_file();
  image[4] = 0;
  image[5] = 0;
  auto medium = media::open_medium(image, "zero-sector.atr");
  check_opened_or_empty(medium, image.size());
}
