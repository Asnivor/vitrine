// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace media = vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t kSector = 256;

int sectors_on(int track) {
  const int on_side = (track - 1) % 35 + 1;
  return on_side < 18 ? 21 : on_side < 25 ? 19 : on_side < 31 ? 18 : 17;
}

std::size_t c64_sector(int track, int sector) {
  std::size_t offset = 0;
  for (int t = 1; t < track; ++t) {
    offset += static_cast<std::size_t>(sectors_on(t));
  }
  return (offset + static_cast<std::size_t>(sector)) * kSector;
}

Bytes c64_with_file() {
  const auto* blank = media::find_blank("c64");
  REQUIRE(blank != nullptr);
  media::ImageEdit edit(media::open_medium(media::make_blank(*blank, {}), "disk.d64"));
  edit.add(0, "", {"DATA", Bytes{1, 2, 3, 4, 5}, {}, {}});
  return edit.image();
}

std::size_t directory_entry(Bytes& image) {
  const auto directory = c64_sector(18, 1);
  for (std::size_t slot = 0; slot < 8; ++slot) {
    const auto entry = directory + slot * 32;
    if (entry + 32 <= image.size() && image[entry + 2] != 0) {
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

TEST_CASE("CBM DOS cuts a directory sector short", "[media][damage]") {
  Bytes image = c64_with_file();
  image.resize(c64_sector(18, 1) + 32);
  auto medium = media::open_medium(image, "cut.d64");
  check_opened_or_empty(medium, image.size());

  image = c64_with_file();
  image.resize(c64_sector(18, 0) + 32);
  medium = media::open_medium(image, "cut-map.d64");
  check_opened_or_empty(medium, image.size());
}

TEST_CASE("CBM DOS cuts a file data sector short", "[media][damage]") {
  Bytes image = c64_with_file();
  const auto entry = directory_entry(image);
  REQUIRE(entry != 0);
  const int track = image[entry + 3];
  const int sector = image[entry + 4];
  REQUIRE(track >= 1);
  REQUIRE(sector >= 0);
  const auto data = c64_sector(track, sector);
  image.resize(data + 64);
  auto medium = media::open_medium(image, "cut-data.d64");
  check_opened_or_empty(medium, image.size());
}

TEST_CASE("CBM DOS stops directory chains that loop or leave the disk", "[media][damage]") {
  for (const bool loop : {true, false}) {
    Bytes image = c64_with_file();
    const auto directory = c64_sector(18, 1);
    image[directory] = static_cast<std::uint8_t>(loop ? 18 : 255);
    image[directory + 1] = static_cast<std::uint8_t>(loop ? 1 : 255);
    auto medium = media::open_medium(image, loop ? "directory-loop.d64" : "directory-outside.d64");
    check_opened_or_empty(medium, image.size());
  }
}

TEST_CASE("CBM DOS stops file chains that point to themselves or outside", "[media][damage]") {
  for (const bool self : {true, false}) {
    Bytes image = c64_with_file();
    const auto entry = directory_entry(image);
    REQUIRE(entry != 0);
    const int track = image[entry + 3];
    const int sector = image[entry + 4];
    const auto data = c64_sector(track, sector);
    image[data] = static_cast<std::uint8_t>(self ? track : 255);
    image[data + 1] = static_cast<std::uint8_t>(self ? sector : 255);
    auto medium = media::open_medium(image, self ? "file-self.d64" : "file-outside.d64");
    if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
      continue;
    }
    const auto& files = *medium.volumes[0].files;
    const auto listed = files.list();
    REQUIRE_FALSE(listed.empty());
    const auto read = files.read(listed[0]);
    CHECK_FALSE(read.whole());
  }
}

TEST_CASE("CBM DOS handles a directory entry with control codes or an empty name", "[media][damage]") {
  Bytes image = c64_with_file();
  const auto entry = directory_entry(image);
  REQUIRE(entry != 0);
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(entry + 5),
            image.begin() + static_cast<std::ptrdiff_t>(entry + 21), std::uint8_t{0xA0});
  image[entry + 5] = 0x01;
  image[entry + 6] = 0x7F;
  auto medium = media::open_medium(image, "control-name.d64");
  check_opened_or_empty(medium, image.size());

  image = c64_with_file();
  const auto empty_entry = directory_entry(image);
  REQUIRE(empty_entry != 0);
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(empty_entry + 5),
            image.begin() + static_cast<std::ptrdiff_t>(empty_entry + 21), std::uint8_t{0xA0});
  medium = media::open_medium(image, "empty-name.d64");
  check_opened_or_empty(medium, image.size());
}

TEST_CASE("CBM DOS handles zero track and sector geometry fields", "[media][damage]") {
  Bytes image = c64_with_file();
  const auto entry = directory_entry(image);
  REQUIRE(entry != 0);
  image[entry + 3] = 0;
  image[entry + 4] = 0;
  const auto bam = c64_sector(18, 0);
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(bam),
            image.begin() + static_cast<std::ptrdiff_t>(bam + kSector), std::uint8_t{0});
  auto medium = media::open_medium(image, "zero-geometry.d64");
  check_opened_or_empty(medium, image.size());
}
