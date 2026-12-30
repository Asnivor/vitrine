// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace media = vitrine::media;

namespace {

constexpr std::size_t kSector = 256;
constexpr std::size_t kDirectorySector = 0x202;
constexpr std::size_t kDirectoryEntry = kDirectorySector * kSector;
constexpr std::size_t kHeaderSector = 272;
constexpr std::size_t kHeader = kHeaderSector * kSector;
constexpr std::size_t kImage = 35 * 2 * 16 * kSector;

void put_be16(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  data[at] = static_cast<std::uint8_t>(value >> 8);
  data[at + 1] = static_cast<std::uint8_t>(value);
}

void put_be32(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  put_be16(data, at, value >> 16);
  put_be16(data, at + 2, value);
}

std::vector<std::uint8_t> pcos_file(std::uint32_t size = 256) {
  std::vector<std::uint8_t> image(kImage, 0);
  auto directory = std::span(image).subspan(kDirectoryEntry, kSector);
  std::memcpy(directory.data(), "TEST", 4);
  put_be32(directory, 14, kHeaderSector);

  auto header = std::span(image).subspan(kHeader, kSector);
  put_be32(header, 0, size);
  put_be16(header, 4, 1);
  put_be32(header, 0x18, kHeaderSector);
  put_be16(header, 0x18 + 4, 1);
  return image;
}

void exercise(const media::FilingSystem& files) {
  const auto entries = files.list();
  const auto free_bytes = files.free_bytes();
  for (const auto& entry : entries) {
    (void)free_bytes;
    const auto data = files.read(entry);
    CHECK((!data.bad.empty() || !data.problem.empty() || data.whole()));
  }
}

} // namespace

TEST_CASE("PCOS damage: an image cut short in its directory", "[media][damage]") {
  std::vector<std::uint8_t> image(kDirectorySector * kSector, 0);
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  CHECK(media::open_pcos(source) == nullptr);
}

TEST_CASE("PCOS damage: its map sector is cut to zero", "[media][damage]") {
  auto image = pcos_file();
  std::ranges::fill(std::span(image).subspan(0x200 * kSector, kSector), std::uint8_t{0});
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pcos(source);
  REQUIRE(files != nullptr);
  exercise(*files);
  CHECK(files->label().empty());
}

TEST_CASE("PCOS damage: a directory made of every FF byte", "[media][damage]") {
  auto image = pcos_file();
  std::ranges::fill(std::span(image).subspan(kDirectoryEntry, 14 * kSector), std::uint8_t{0xFF});
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  CHECK(media::open_pcos(source) == nullptr);
}

TEST_CASE("PCOS damage: a directory made of every zero byte", "[media][damage]") {
  auto image = pcos_file();
  std::ranges::fill(std::span(image).subspan(kDirectoryEntry, 14 * kSector), std::uint8_t{0});
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  CHECK(media::open_pcos(source) == nullptr);
}

TEST_CASE("PCOS damage: empty and control-code directory names", "[media][damage]") {
  for (const std::array<std::uint8_t, 2> name : {std::array<std::uint8_t, 2>{0, 'A'},
                                                 std::array<std::uint8_t, 2>{1, 'A'}}) {
    auto image = pcos_file();
    auto entry = std::span(image).subspan(kDirectoryEntry, 18);
    entry[0] = name[0];
    entry[1] = name[1];
    std::ranges::fill(entry.subspan(2, 12), std::uint8_t{0});
    const auto source = std::make_shared<media::MemorySource>(std::move(image));
    CHECK(media::open_pcos(source) == nullptr);
  }
}

TEST_CASE("PCOS damage: a file's data sector is unreadable", "[media][damage]") {
  auto image = pcos_file();
  std::vector<media::Range> bad{{kHeader, kSector}};
  const auto source =
      std::make_shared<media::MemorySource>(std::move(image), std::move(bad));
  const auto files = media::open_pcos(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  (void)files->free_bytes();
  CHECK_FALSE(data.bad.empty());
  CHECK(data.bytes.size() == 256);
}

TEST_CASE("PCOS damage: a zero run count has no byte data", "[media][damage]") {
  auto image = pcos_file();
  auto header = std::span(image).subspan(kHeader, kSector);
  put_be32(header, 0, 0);
  put_be16(header, 4, 0);
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pcos(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK(data.bytes.empty());
  CHECK(data.whole());
}
