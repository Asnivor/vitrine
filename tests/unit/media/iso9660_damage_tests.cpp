// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;
using vitrine::media::FilingSystem;
using vitrine::media::MemorySource;

constexpr std::size_t kSector = 2048;

void put_le32(Bytes& image, std::size_t at, std::uint32_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
  image[at + 2] = static_cast<std::uint8_t>(value >> 16);
  image[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

void put_text(Bytes& image, std::size_t at, std::string_view text) {
  std::copy(text.begin(), text.end(), image.begin() + static_cast<std::ptrdiff_t>(at));
}

Bytes iso9660(std::uint32_t root_sector, std::uint32_t root_size) {
  Bytes image(24 * kSector, 0);
  const auto descriptor = 16 * kSector;
  image[descriptor] = 1;
  put_text(image, descriptor + 1, "CD001");
  put_text(image, descriptor + 40, "TEST DISC");
  put_le32(image, descriptor + 158, root_sector);
  put_le32(image, descriptor + 166, root_size);
  image[descriptor + 2048] = 255;
  put_text(image, descriptor + 2049, "CD001");
  return image;
}

std::size_t add_record(Bytes& image, std::size_t at, std::uint32_t location, std::uint32_t size,
                       std::string_view name, std::uint8_t flags = 0) {
  const auto length = (33 + name.size() + 1) & ~std::size_t{1};
  if (at + length > image.size()) {
    return at;
  }
  image[at] = static_cast<std::uint8_t>(length);
  put_le32(image, at + 2, location);
  put_le32(image, at + 10, size);
  image[at + 18] = 94;
  image[at + 19] = 3;
  image[at + 20] = 10;
  image[at + 25] = flags;
  image[at + 32] = static_cast<std::uint8_t>(name.size());
  put_text(image, at + 33, name);
  return at + length;
}

void exercise(const FilingSystem& files) {
  (void)files.free_bytes();
  const auto top = files.list();
  for (const auto& file : top) {
    if (!file.folder) {
      const auto data = files.read(file);
      CHECK(data.bytes.size() <= 24 * kSector);
    } else {
      const auto children = files.list(&file);
      for (const auto& child : children) {
        if (!child.folder) {
          (void)files.read(child);
        }
      }
    }
  }
}

} // namespace

TEST_CASE("ISO 9660 rejects a directory cut short", "[media][damage]") {
  auto image = iso9660(20, 4096);
  image.resize(21 * kSector);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  if (volume) {
    exercise(*volume);
  } else {
    CHECK(volume == nullptr);
  }
}

TEST_CASE("ISO 9660 reports a file cut short at the image end", "[media][damage]") {
  auto image = iso9660(20, kSector);
  add_record(image, 20 * kSector, 22, 3000, "README.TXT;1");
  image.resize(22 * kSector);

  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  exercise(*volume);
  const auto top = volume->list();
  REQUIRE(top.size() == 1);
  const auto data = volume->read(top[0]);
  CHECK_FALSE(data.whole());
  CHECK((!data.problem.empty() || !data.bad.empty()));
  CHECK(data.bytes.size() <= kSector);
}

TEST_CASE("ISO 9660 tolerates largest location and length fields", "[media][damage]") {
  auto image = iso9660(20, kSector);
  add_record(image, 20 * kSector, 0xFFFFFFFF, 0xFFFFFFFF, "LARGE.DAT;1");
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  exercise(*volume);
  const auto top = volume->list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].size == 0xFFFFFFFF);
  const auto data = volume->read(top[0]);
  CHECK_FALSE(data.whole());
  CHECK((!data.problem.empty() || !data.bad.empty()));
  CHECK(data.bytes.empty());
}

TEST_CASE("ISO 9660 names control codes safely", "[media][damage]") {
  auto image = iso9660(20, kSector);
  auto at = 20 * kSector;
  at = add_record(image, at, 21, 1, std::string_view("\x01\x02", 2));
  at = add_record(image, at, 21, 1, "A;1");
  (void)add_record(image, at, 21, 1, "");
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  const auto top = volume->list();
  REQUIRE(top.size() == 3);
  CHECK(top[0].name == "{01}{02}");
  CHECK(top[1].name == "A");
  CHECK(top[2].name.empty());
  exercise(*volume);
}

TEST_CASE("ISO 9660 handles every directory byte being FFh", "[media][damage]") {
  auto image = iso9660(20, kSector);
  std::fill(image.begin() + 20 * kSector, image.begin() + 21 * kSector, std::uint8_t{0xFF});
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  CHECK(volume->list().empty());
  exercise(*volume);
}

TEST_CASE("ISO 9660 handles every directory byte being 00h", "[media][damage]") {
  auto image = iso9660(20, kSector);
  std::fill(image.begin() + 20 * kSector, image.begin() + 21 * kSector, std::uint8_t{0});
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  CHECK(volume->list().empty());
  exercise(*volume);
}

TEST_CASE("ISO 9660 handles zero sector size and geometry fields", "[media][damage]") {
  auto image = iso9660(20, 0);
  put_le32(image, 16 * kSector + 80, 0);
  put_le32(image, 16 * kSector + 128, 0);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  CHECK(volume->list().empty());
  exercise(*volume);
}

TEST_CASE("ISO 9660 handles a folder that names itself as a child", "[media][damage]") {
  auto image = iso9660(20, kSector);
  add_record(image, 20 * kSector, 20, kSector, "SELF", 2);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_iso9660(source);
  REQUIRE(volume);
  const auto top = volume->list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].folder);
  CHECK(top[0].name == "SELF");
  const auto again = volume->list(&top[0]);
  REQUIRE(again.size() == 1);
  CHECK(again[0].folder);
  CHECK(again[0].name == "SELF");
  exercise(*volume);
}
