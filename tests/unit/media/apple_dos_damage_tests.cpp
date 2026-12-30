// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kTrackSector = 16;
constexpr std::size_t kSectorBytes = 256;

std::size_t place(std::size_t track, std::size_t sector) {
  return (track * kTrackSector + sector) * kSectorBytes;
}

void put_le16(Bytes& image, std::size_t at, std::uint32_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

Bytes add_apple_file(std::string_view name, const Bytes& contents) {
  const auto* blank = find_blank("apple2");
  REQUIRE(blank != nullptr);
  ImageEdit edit(open_medium(make_blank(*blank, {}), "disk.dsk"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {std::string(name), contents, "text", {}});
  return edit.image();
}

std::size_t catalogue_entry(const Bytes& image) {
  (void)image;
  return place(17, 15) + 0x0B;
}

void exercise(const Bytes& image) {
  const auto medium = open_medium(image, "disk.dsk");
  if (medium.volumes.empty()) {
    return;
  }
  REQUIRE(medium.volumes.size() <= 1);
  for (const auto& volume : medium.volumes) {
    if (!volume.files) {
      continue;
    }
    const auto free = volume.files->free_bytes();
    if (free) {
      CHECK(*free <= 16u * 1024u * 1024u);
    }
    const auto entries = volume.files->list();
    for (const auto& entry : entries) {
      const auto data = volume.files->read(entry);
      if (data.bad.empty() && data.problem.empty()) {
        CHECK(data.bytes.size() <= 16u * 1024u * 1024u);
      }
    }
  }
}

} // namespace

TEST_CASE("AppleDOS damage: all-zero and all-FF catalogue sectors have no files", "[media][damage]") {
  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    auto image = add_apple_file("TEXT", {1, 2, 3});
    const std::size_t catalogue = place(17, 15);
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(catalogue), kSectorBytes, fill);
    exercise(image);
    const auto medium = open_medium(image, "disk.dsk");
    if (!medium.volumes.empty() && medium.volumes[0].files) {
      CHECK(medium.volumes[0].files->list().empty());
    }
  }
}

TEST_CASE("AppleDOS damage: a cut short catalogue chain is bounded", "[media][damage]") {
  auto image = add_apple_file("CHAIN", {1, 2, 3});
  const std::size_t catalogue = place(17, 15);
  image[catalogue + 1] = 17;
  image[catalogue + 2] = 0xFF;
  exercise(image);
  CHECK(image.size() == 35u * 4096u);
}

TEST_CASE("AppleDOS damage: a file chain that points past the disk is broken", "[media][damage]") {
  auto image = add_apple_file("OFFEND", Bytes(600, 0x56));
  const std::size_t entry = catalogue_entry(image);
  const std::uint8_t track = image[entry];
  const std::uint8_t sector = image[entry + 1];
  const std::size_t list = place(track, sector);
  image[list + 0x0C] = 0xFF;
  image[list + 0x0D] = 0xFF;

  exercise(image);
  const auto medium = open_medium(image, "disk.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto entries = medium.volumes[0].files->list();
    REQUIRE(entries.size() == 1);
    const auto data = medium.volumes[0].files->read(entries[0]);
    CHECK_FALSE(data.whole());
  }
}

TEST_CASE("AppleDOS damage: missing file bytes are bad and not returned as an enormous file", "[media][damage]") {
  auto image = add_apple_file("DATA", Bytes(600, 0x71));
  const std::size_t entry = catalogue_entry(image);
  const std::uint8_t track = image[entry];
  const std::uint8_t sector = image[entry + 1];
  const std::size_t list = place(track, sector);
  image[list + 0x0C] = 35;
  image[list + 0x0D] = 15;
  put_le16(image, entry + 33, 65535);

  exercise(image);
  const auto medium = open_medium(image, "disk.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto entries = medium.volumes[0].files->list();
    REQUIRE(entries.size() == 1);
    const auto data = medium.volumes[0].files->read(entries[0]);
    CHECK_FALSE(data.bytes.size() > 16u * 1024u * 1024u);
    CHECK_FALSE(data.whole());
  }
}

TEST_CASE("AppleDOS damage: control codes empty names and full-byte names are safe", "[media][damage]") {
  auto image = add_apple_file("NAME", {1, 2, 3});
  const std::size_t entry = catalogue_entry(image);
  image[entry + 3] = 0;
  image[entry + 4] = 0x7F;
  for (std::size_t i = 5; i < 33; ++i) {
    image[entry + i] = 0xFF;
  }

  const auto hostile = open_medium(image, "disk.dsk");
  if (!hostile.volumes.empty() && hostile.volumes[0].files) {
    const auto entries = hostile.volumes[0].files->list();
    for (const auto& item : entries) {
      (void)hostile.volumes[0].files->read(item);
    }
  }

  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(entry + 3), 30, std::uint8_t{' '});
  exercise(image);
}

TEST_CASE("AppleDOS damage: zero sector size or geometry fields give no usable volume", "[media][damage]") {
  auto image = add_apple_file("ZERO", {4, 5, 6});
  const std::size_t vtoc = place(17, 0);
  for (const std::size_t at : {std::size_t{0x34}, std::size_t{0x35}, std::size_t{0x36},
                                std::size_t{0x37}}) {
    auto damaged = image;
    damaged[vtoc + at] = 0;
    if (at == 0x36) {
      damaged[vtoc + 0x37] = 0;
    }
    const auto medium = open_medium(damaged, "disk.dsk");
    CHECK((medium.volumes.empty() || !medium.volumes[0].files));
  }
}

} // namespace vitrine::media
