// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kTrackSectors = 10;
constexpr std::size_t kTrack = kTrackSectors * kSector;
constexpr std::size_t kDirectoryCylinder = 17;
constexpr std::size_t kDirectory = kDirectoryCylinder * kTrack;

void put(Bytes& image, std::size_t at, std::initializer_list<unsigned> bytes) {
  for (const unsigned byte : bytes) {
    image.at(at++) = static_cast<std::uint8_t>(byte);
  }
}

void put(Bytes& image, std::size_t at, std::string_view text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    image.at(at + i) = static_cast<std::uint8_t>(text[i]);
  }
}

void put_le16(Bytes& image, std::size_t at, unsigned value) {
  image.at(at) = static_cast<std::uint8_t>(value);
  image.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
}

media::FluxLayout layout() {
  media::FluxLayout result;
  result.cylinders = 35;
  result.sides = 1;
  result.sectors = static_cast<int>(kTrackSectors);
  result.sector_size = static_cast<int>(kSector);
  return result;
}

std::size_t entry_at(std::size_t sector, std::size_t number) {
  return kDirectory + sector * kSector + number * 32;
}

Bytes base_image() {
  Bytes image(35 * kTrack, 0xE5);
  put(image, 0, {0, 0, kDirectoryCylinder});
  for (std::size_t c = 0; c < 256; ++c) {
    image[kDirectory + c] = c < 35 ? 0xFC : 0xFF;
  }
  put(image, kDirectory + 0xD0, "VITRINE");

  const std::size_t directory = entry_at(2, 0);
  put(image, directory, {0x5D, 0, 0, 0, 0});
  put(image, directory + 5, "DIR     SYS");
  put_le16(image, directory + 20, 10);
  put(image, directory + 22, {0xFF, 0xFF});
  return image;
}

void put_file(Bytes& image, std::size_t at, std::string_view name, unsigned used, unsigned sectors,
              std::initializer_list<unsigned> parts) {
  put(image, at, {0x10, 0, 0, used, 0});
  put(image, at + 5, name);
  put_le16(image, at + 20, sectors);
  std::size_t p = at + 22;
  for (const unsigned value : parts) {
    image.at(p++) = static_cast<std::uint8_t>(value);
  }
  for (; p < at + 32; ++p) {
    image.at(p) = 0xFF;
  }
}

void exercise(const media::FilingSystem& files) {
  auto free = files.free_bytes();
  CHECK((free.has_value() == false || *free <= 35 * kTrack));
  const auto entries = files.list();
  for (const auto& entry : entries) {
    const auto data = files.read(entry);
    CHECK(data.bytes.size() <= 35 * kTrack);
  }
}

} // namespace

TEST_CASE("TRSDOS directory cut short at the entry table", "[media][damage]") {
  Bytes image = base_image();
  image.resize(kDirectory + 512);

  std::unique_ptr<media::FilingSystem> files;
  try {
    files = media::open_trs_dos(std::make_shared<media::MemorySource>(image), layout());
  } catch (const std::out_of_range&) {
  }
  if (files) {
    exercise(*files);
  }

  const Bytes one_byte(1, 0xFE);
  (void)media::open_trs_dos(std::make_shared<media::MemorySource>(one_byte), layout());
}

TEST_CASE("TRSDOS allocation map cut short", "[media][damage]") {
  Bytes image = base_image();
  image.resize(kDirectory + kSector);

  std::unique_ptr<media::FilingSystem> files;
  try {
    files = media::open_trs_dos(std::make_shared<media::MemorySource>(image), layout());
  } catch (const std::out_of_range&) {
  }
  if (files) {
    exercise(*files);
  }
}

TEST_CASE("TRSDOS file data cut short is reported as damaged", "[media][damage]") {
  Bytes image = base_image();
  put_file(image, entry_at(3, 0), "PROGRAM CMD", 20, 1, {3, 0, 0xFF, 0xFF});

  std::vector<media::Range> bad;
  bad.push_back({30 * kSector, kSector});
  const auto source = std::make_shared<media::MemorySource>(image, std::move(bad));
  auto files = media::open_trs_dos(source, layout());
  REQUIRE(files);
  exercise(*files);

  const auto entries = files->list();
  REQUIRE(entries.size() >= 1);
  bool found = false;
  for (const auto& entry : entries) {
    if (entry.name == "PROGRAM/CMD") {
      found = true;
      const auto data = files->read(entry);
      CHECK_FALSE(data.whole());
      CHECK_FALSE(data.bad.empty());
    }
  }
  CHECK(found);
}

TEST_CASE("TRSDOS continuation points past the disk", "[media][damage]") {
  Bytes image = base_image();
  put_file(image, entry_at(3, 0), "PAST    CMD", 20, 1, {35, 0, 0xFF, 0xFF});

  auto files = media::open_trs_dos(std::make_shared<media::MemorySource>(image), layout());
  CHECK((files == nullptr || files->list().empty()));
  if (files) {
    exercise(*files);
  }
}

TEST_CASE("TRSDOS names contain control codes or are empty", "[media][damage]") {
  Bytes control = base_image();
  put_file(control, entry_at(3, 0), "BAD\x01    CMD", 20, 1, {3, 0, 0xFF, 0xFF});
  CHECK(media::open_trs_dos(std::make_shared<media::MemorySource>(control), layout()) == nullptr);

  Bytes empty = base_image();
  put_file(empty, entry_at(3, 0), "           ", 20, 1, {3, 0, 0xFF, 0xFF});
  auto files = media::open_trs_dos(std::make_shared<media::MemorySource>(empty), layout());
  if (files) {
    exercise(*files);
  }
}

TEST_CASE("TRSDOS directory full of FF or zero bytes gives no volume", "[media][damage]") {
  Bytes ff = base_image();
  for (std::size_t i = kDirectory; i < kDirectory + kTrack; ++i) {
    ff[i] = 0xFF;
  }
  CHECK(media::open_trs_dos(std::make_shared<media::MemorySource>(ff), layout()) == nullptr);

  Bytes zero = base_image();
  for (std::size_t i = kDirectory; i < kDirectory + kTrack; ++i) {
    zero[i] = 0;
  }
  CHECK(media::open_trs_dos(std::make_shared<media::MemorySource>(zero), layout()) == nullptr);
}

TEST_CASE("TRSDOS zero sector size or geometry gives no volume", "[media][damage]") {
  const Bytes image = base_image();
  media::FluxLayout zero_sector = layout();
  zero_sector.sector_size = 0;
  CHECK(media::open_trs_dos(std::make_shared<media::MemorySource>(image), zero_sector) == nullptr);

  media::FluxLayout zero_geometry = layout();
  zero_geometry.cylinders = 0;
  CHECK(media::open_trs_dos(std::make_shared<media::MemorySource>(image), zero_geometry) == nullptr);
}
