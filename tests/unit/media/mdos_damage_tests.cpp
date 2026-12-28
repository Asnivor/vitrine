// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 512;
constexpr std::size_t kDirectory = 6 * kSector;
constexpr std::size_t kEntry = 32;

Bytes mdos_file(std::size_t size) {
  Bytes image = media::make_blank(*media::find_blank("d80"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.d80"));
  (void)edit.add(0, "", {"DATA", Bytes(size, 0x5A), "sequential", {}});
  return edit.image();
}

void put_le16(Bytes& image, std::size_t at, std::uint16_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put_next(Bytes& image, std::uint64_t sector, std::uint16_t value) {
  constexpr std::size_t kPerTable = 341;
  const std::size_t at =
      512 + sector / kPerTable * kSector + sector % kPerTable / 2 * 3;
  auto& shared = image[at + 1];
  if (sector % kPerTable % 2 == 0) {
    image[at] = static_cast<std::uint8_t>(value);
    shared = static_cast<std::uint8_t>((shared & 0x0F) | (value >> 8) << 4);
  } else {
    image[at + 2] = static_cast<std::uint8_t>(value);
    shared = static_cast<std::uint8_t>((shared & 0xF0) | value >> 8);
  }
}

void exercise(const Bytes& image) {
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mdos(source);
  if (!files) {
    return;
  }
  const auto free = files->free_bytes();
  REQUIRE(free);
  CHECK(*free <= static_cast<std::uint64_t>(1705) * kSector);
  const auto list = files->list();
  for (const auto& file : list) {
    (void)files->read(file);
  }
}

} // namespace

TEST_CASE("MDOS damage: an image cut short at the directory gives no volume", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("d80"), {});
  image.resize(13 * kSector);
  CHECK(media::open_mdos(std::make_shared<media::MemorySource>(image)) == nullptr);
}

TEST_CASE("MDOS damage: a cut sector map leaves a damaged file chain", "[media][damage]") {
  Bytes image = mdos_file(600);
  put_next(image, 14, 0);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mdos(source);
  REQUIRE(files);
  const auto list = files->list();
  REQUIRE(list.size() == 1);
  const auto read = files->read(list[0]);
  CHECK_FALSE(read.whole());
  CHECK_FALSE(read.problem.empty());
  CHECK(read.bytes.size() <= 512);
  CHECK(*files->free_bytes() <= 1440 * kSector);
}

TEST_CASE("MDOS damage: a file whose data are cut short is bad", "[media][damage]") {
  Bytes image = mdos_file(600);
  const auto source =
      std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{14 * kSector, 512}});
  const auto files = media::open_mdos(source);
  REQUIRE(files);
  const auto list = files->list();
  REQUIRE(list.size() == 1);
  const auto read = files->read(list[0]);
  CHECK_FALSE(read.whole());
  CHECK_FALSE(read.bad.empty());
  CHECK(read.bytes.size() == 600);
}

TEST_CASE("MDOS damage: a chain that loops reports the loop", "[media][damage]") {
  Bytes image = mdos_file(1100);
  put_next(image, 14, 20);
  put_next(image, 20, 14);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mdos(source);
  REQUIRE(files);
  const auto list = files->list();
  REQUIRE(list.size() == 1);
  const auto read = files->read(list[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.problem == "its chain of sectors loops");
  CHECK(read.bytes.size() <= 1024);
}

TEST_CASE("MDOS damage: a chain that points to itself reports the loop", "[media][damage]") {
  Bytes image = mdos_file(600);
  put_next(image, 14, 14);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mdos(source);
  REQUIRE(files);
  const auto list = files->list();
  REQUIRE(list.size() == 1);
  const auto read = files->read(list[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.problem == "its chain of sectors loops");
  CHECK(read.bytes.size() == 512);
}

TEST_CASE("MDOS damage: largest file fields stay bounded", "[media][damage]") {
  Bytes image = mdos_file(600);
  for (std::size_t at = kDirectory; at < kDirectory + 8 * kSector; at += kEntry) {
    if (image[at] != 0xE5 && image[at] != 0) {
      put_le16(image, at + 11, 0xFFFF);
      image[at + 21] = 0xFF;
      put_le16(image, at + 17, 14);
      break;
    }
  }
  put_next(image, 14, 0xE00);
  exercise(image);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mdos(source);
  REQUIRE(files);
  const auto list = files->list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].size == 0xFFFFFF);
  const auto read = files->read(list[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.bytes.size() <= kSector);
}

TEST_CASE("MDOS damage: hostile names and zero geometry do not crash", "[media][damage]") {
  Bytes image = mdos_file(100);
  bool found = false;
  for (std::size_t at = kDirectory; at < kDirectory + 8 * kSector; at += kEntry) {
    if (image[at] != 0xE5 && image[at] != 0) {
      found = true;
      image[at + 1] = 0x01;
      image[at + 2] = 0x7F;
      image[at + 3] = 0;
      exercise(image);
      image[at + 1] = 0;
      break;
    }
  }
  REQUIRE(found);
  exercise(image);

  image = media::make_blank(*media::find_blank("d80"), {});
  for (std::size_t at = kDirectory; at < kDirectory + 8 * kSector; at += kEntry) {
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), kEntry, std::uint8_t{0xFF});
  }
  exercise(image);

  for (std::size_t at = kDirectory; at < kDirectory + 8 * kSector; at += kEntry) {
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), kEntry, std::uint8_t{0});
  }
  image[0xB2] = 0;
  image[0xB3] = 0;
  CHECK(media::open_mdos(std::make_shared<media::MemorySource>(image)) == nullptr);

  std::fill(image.begin(), image.end(), std::uint8_t{0});
  exercise(image);
}
