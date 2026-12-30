// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kTracks = 40;
constexpr std::size_t kSectors = 16;
constexpr std::size_t kSector = 128;
constexpr std::size_t kData = 126;
constexpr std::size_t kDisk = kTracks * kSectors * kSector;
constexpr std::size_t kMappedSectors = (kTracks - 1) * kSectors;

std::size_t sector_offset(std::size_t track, std::size_t sector) {
  return (track * kSectors + sector) * kSector;
}

void put(Bytes& image, std::size_t offset, std::string_view text) {
  std::ranges::copy(text, image.begin() + static_cast<std::ptrdiff_t>(offset));
}

void put(Bytes& image, std::size_t offset, std::initializer_list<unsigned int> bytes) {
  for (const unsigned int byte : bytes) {
    image.at(offset++) = static_cast<std::uint8_t>(byte);
  }
}

void put(Bytes& image, std::size_t offset, const Bytes& bytes) {
  std::ranges::copy(bytes, image.begin() + static_cast<std::ptrdiff_t>(offset));
}

Bytes disk_with_entry() {
  Bytes image(kDisk, 0);
  put(image, 0, {'T', ':'});
  put(image, 2, "HELLO   ");
  put(image, 10, {1, 1, 0, 0, 0x2C, 0x01}); // track 1, sector 1; bytes 0 to 300
  put(image, sector_offset(1, 1), Bytes(kData, 0x11));
  put(image, sector_offset(1, 1) + kData, {1, 2});
  put(image, sector_offset(1, 2), Bytes(kData, 0x22));
  put(image, sector_offset(1, 2) + kData, {2, 1});
  put(image, sector_offset(2, 1), Bytes(kData, 0x33));
  put(image, sector_offset(2, 1) + kData, {0, 0});
  for (const std::size_t n : {17, 18, 33}) {
    image[15 * kSector + n / 8] |= static_cast<std::uint8_t>(1u << (n % 8));
  }
  return image;
}

void exercise(std::unique_ptr<media::FilingSystem>& files) {
  REQUIRE(files != nullptr);
  const auto free = files->free_bytes();
  if (free) {
    CHECK(*free <= kMappedSectors * kSector);
  }
  const auto entries = files->list();
  for (const auto& entry : entries) {
    CHECK(entry.name.size() <= 8);
    CHECK(entry.size <= kDisk);
    try {
      const auto data = files->read(entry);
      CHECK(data.bytes.size() <= kDisk);
      for (const auto& bad : data.bad) {
        CHECK(bad.offset <= kDisk);
        CHECK(bad.length <= kDisk);
        CHECK(bad.offset + bad.length <= kDisk);
      }
    } catch (const std::runtime_error&) {
      // The filing-system contract permits the reader to report an implementation limit this way.
    }
  }
}

TEST_CASE("VZ DOS: a directory cut short gives no volume", "[media][damage]") {
  Bytes image(kDisk, 0);
  auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
  CHECK(files == nullptr);

  image.resize(kDisk - 1);
  files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
  CHECK(files == nullptr);
}

TEST_CASE("VZ DOS: a full directory of erased entries gives no volume", "[media][damage]") {
  SECTION("Every directory byte is zero") {
    const Bytes image(kDisk, 0);
    CHECK(media::open_vz_dos(std::make_shared<media::MemorySource>(image)) == nullptr);
  }
  SECTION("Every directory byte is FFh") {
    const Bytes image(kDisk, 0xFF);
    CHECK(media::open_vz_dos(std::make_shared<media::MemorySource>(image)) == nullptr);
  }
  SECTION("The directory is unreadable") {
    const Bytes image(kDisk, 0);
    const auto source = std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{0, kSector}});
    CHECK(media::open_vz_dos(source) == nullptr);
  }
}

TEST_CASE("VZ DOS: control codes and empty directory names give no volume", "[media][damage]") {
  for (const Bytes& name : {Bytes{' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '},
                           Bytes{'\n', 'N', 'A', 'M', 'E', ' ', ' ', ' '},
                           Bytes{0x7F, 'N', 'A', 'M', 'E', ' ', ' ', ' '}}) {
    Bytes image(kDisk, 0);
    put(image, 0, {'T', ':'});
    std::ranges::copy(name, image.begin() + 2);
    put(image, 10, {1, 1, 0, 0, 1, 0});
    put(image, sector_offset(1, 1), Bytes(kData, 0));
    put(image, sector_offset(1, 1) + kData, {0, 0});
    CHECK(media::open_vz_dos(std::make_shared<media::MemorySource>(image)) == nullptr);
  }
}

TEST_CASE("VZ DOS: largest lengths stay bounded and invalid numbers give no volume", "[media][damage]") {
  SECTION("A 65535-byte length stays bounded") {
    Bytes image(kDisk, 0);
    put(image, 0, {'B', ':'});
    put(image, 2, "MAXIMUM ");
    put(image, 10, {39, 15, 0, 0, 0xFF, 0xFF});
    put(image, sector_offset(39, 15), Bytes(kData, 0x44));
    put(image, sector_offset(39, 15) + kData, {0, 0});

    auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
    exercise(files);
  }
  SECTION("The largest track and sector fields are invalid") {
    Bytes image(kDisk, 0);
    put(image, 0, {'D', ':'});
    put(image, 2, "MAX     ");
    put(image, 10, {0xFF, 0xFF, 0, 0, 0, 0});
    CHECK(media::open_vz_dos(std::make_shared<media::MemorySource>(image)) == nullptr);
  }
}

TEST_CASE("VZ DOS: an unreadable allocation map is harmless", "[media][damage]") {
  Bytes image = disk_with_entry();
  const auto source =
      std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{sector_offset(0, 15), kSector}});
  auto files = media::open_vz_dos(source);
  exercise(files);
  if (files != nullptr) {
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
  }
}

TEST_CASE("VZ DOS: a file with unreadable data reports bad bytes", "[media][damage]") {
  Bytes image = disk_with_entry();
  const auto source =
      std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{sector_offset(1, 2), kSector}});
  auto files = media::open_vz_dos(source);
  exercise(files);
  if (files != nullptr) {
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
    const auto data = files->read(entries.front());
    CHECK_FALSE(data.whole());
    CHECK_FALSE(data.bad.empty());
  }
}

TEST_CASE("VZ DOS: sector chains which point to themselves or loop report damage", "[media][damage]") {
  SECTION("A link points at the first sector") {
    Bytes image = disk_with_entry();
    put(image, sector_offset(1, 1) + kData, {1, 1});
    auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
    REQUIRE(files != nullptr);
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
    const auto data = files->read(entries.front());
    CHECK_FALSE(data.whole());
    CHECK(data.problem == "the chain of blocks loops");
  }
  SECTION("Two links form a loop") {
    Bytes image = disk_with_entry();
    put(image, sector_offset(1, 2) + kData, {1, 1});
    auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
    REQUIRE(files != nullptr);
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
    const auto data = files->read(entries.front());
    CHECK_FALSE(data.whole());
    CHECK(data.problem == "the chain of blocks loops");
  }
}

TEST_CASE("VZ DOS: sector chains which leave or end before the file report damage", "[media][damage]") {
  SECTION("A link is past the disk") {
    Bytes image = disk_with_entry();
    put(image, sector_offset(1, 1) + kData, {40, 0});
    auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
    REQUIRE(files != nullptr);
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
    const auto data = files->read(entries.front());
    CHECK_FALSE(data.whole());
    CHECK(data.problem == "its chain leaves the disk");
  }
  SECTION("The chain has a zero link before the length ends") {
    Bytes image = disk_with_entry();
    put(image, sector_offset(1, 1) + kData, {0, 0});
    auto files = media::open_vz_dos(std::make_shared<media::MemorySource>(image));
    REQUIRE(files != nullptr);
    const auto entries = files->list();
    REQUIRE(entries.size() == 1);
    const auto data = files->read(entries.front());
    CHECK_FALSE(data.whole());
    CHECK(data.problem == "its chain ends before the file's length");
  }
}

} // namespace
} // namespace vitrine
