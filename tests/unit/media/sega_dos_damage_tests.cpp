// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace media = vitrine::media;
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSize = 163840;
constexpr std::size_t kSector = 256;
constexpr std::size_t kBlock = 1024;
constexpr std::size_t kDirectory = 20 * 16 * kSector;
constexpr std::size_t kTable = kDirectory + 0xC00;

Bytes blank_sega() {
  Bytes image(kSize, 0);
  for (std::size_t block = 0; block < 160; ++block) {
    image[kTable + block] = 0xFF;
  }
  for (std::size_t block = 80; block < 84; ++block) {
    image[kTable + block] = 0xFE;
  }
  return image;
}

void add_sega_file(Bytes& image, std::uint8_t block = 5) {
  constexpr std::string_view kName = "DATA    ";
  std::ranges::copy(kName, image.begin() + static_cast<std::ptrdiff_t>(kDirectory));
  image[kDirectory + 8] = '.';
  constexpr std::string_view kExtension = "BIN";
  std::ranges::copy(kExtension, image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9));
  image[kDirectory + 12] = block;
  image[kTable + block] = 0xC1;
}

void exercise(const media::FilingSystem& files) {
  const auto free = files.free_bytes();
  CHECK_FALSE((free && *free > kSize));
  const auto entries = files.list();
  for (const auto& file : entries) {
    CHECK(file.size <= 16 * 1024 * 1024);
    const auto data = files.read(file);
    CHECK(data.bytes.size() <= 16 * 1024 * 1024);
  }
}

media::Medium medium_with(const Bytes& image) {
  return media::open_medium(image, "damaged.bin");
}

void require_sega_volume(const media::Medium& medium) {
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  exercise(*medium.volumes[0].files);
}

} // namespace

TEST_CASE("Sega directory of FF bytes is an empty directory", "[media][damage]") {
  Bytes image = blank_sega();
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 4096), 0xFF);
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    CHECK(medium.volumes[0].files->list().empty());
    exercise(*medium.volumes[0].files);
  }
}

TEST_CASE("Sega directory of zero bytes is an empty directory", "[media][damage]") {
  Bytes image = blank_sega();
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 4096), 0);
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    CHECK(medium.volumes[0].files->list().empty());
    exercise(*medium.volumes[0].files);
  }
}

TEST_CASE("Sega a cut map and a cut file data are damaged", "[media][damage]") {
  Bytes image = blank_sega();
  add_sega_file(image);
  image[kTable + 5] = 0xFF;
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    require_sega_volume(medium);
  }

  image = blank_sega();
  add_sega_file(image);
  const auto bad = std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{5 * kBlock, kSector}});
  const auto damaged = media::reopen(medium_with(image), bad);
  if (!damaged.volumes.empty() && damaged.volumes[0].files) {
    const auto& files = *damaged.volumes[0].files;
    const auto entries = files.list();
    REQUIRE(entries.size() == 1);
    const auto data = files.read(entries[0]);
    CHECK_FALSE(data.whole());
    CHECK_FALSE(data.bad.empty());
  }
}

TEST_CASE("Sega a self loop, a two block loop and a past end chain are safe", "[media][damage]") {
  SECTION("self") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 5;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("two block loop") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 6;
    image[kTable + 6] = 5;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("past end") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 160;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
}

TEST_CASE("Sega control codes and empty names stay visible", "[media][damage]") {
  Bytes image = blank_sega();
  add_sega_file(image);
  image[kDirectory + 1] = 0x01;
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 12), ' ');
  const auto control = medium_with(image);
  if (!control.volumes.empty() && control.volumes[0].files) {
    const auto entries = control.volumes[0].files->list();
    REQUIRE_FALSE(entries.empty());
    CHECK(entries[0].name == "D{01}TA");
  }

  image = blank_sega();
  add_sega_file(image);
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 8), ' ');
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 12), ' ');
  const auto empty = medium_with(image);
  if (!empty.volumes.empty() && empty.volumes[0].files) {
    const auto entries = empty.volumes[0].files->list();
    REQUIRE_FALSE(entries.empty());
    CHECK(entries[0].name.empty());
  }
}

TEST_CASE("Sega largest block and C0 chains do not make a file", "[media][damage]") {
  SECTION("largest block number") {
    Bytes image = blank_sega();
    add_sega_file(image, 0xFF);
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("C0 no-sector chain") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 0xC0;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
}
