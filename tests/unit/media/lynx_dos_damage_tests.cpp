// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace media = vitrine::media;

namespace {

constexpr std::size_t kBlock = 256;
constexpr std::size_t kRecord = 32;
constexpr std::size_t kRecordTable = 4 * kBlock;

void put_le32(std::vector<std::uint8_t>& image, std::size_t at, std::uint32_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
  image[at + 2] = static_cast<std::uint8_t>(value >> 16);
  image[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

std::vector<std::uint8_t> lynx_image() {
  std::vector<std::uint8_t> image(16 * kBlock, 0);
  std::memcpy(image.data() + 16, "Lynx disks, Copyright", 21);
  put_le32(image, 8, 1);
  put_le32(image, 12, 16);

  image[kRecordTable + 3 * kRecord + 8] = 160;
  put_le32(image, kRecordTable + 3 * kRecord + 16, 5);
  put_le32(image, 5 * kBlock + 1 * kRecord + 8, 32);
  image[5 * kBlock + 1 * kRecord] = 0xFF;
  put_le32(image, 5 * kBlock + 1 * kRecord + 16, 6);
  put_le32(image, 5 * kBlock + 2 * kRecord + 8, 256);
  image[5 * kBlock + 2 * kRecord + 1] = 0;
  put_le32(image, 5 * kBlock + 2 * kRecord + 16, 7);

  std::memcpy(image.data() + 6 * kBlock, "FILE", 4);
  image[6 * kBlock + 30] = 2;
  return image;
}

void use_entries(const media::FilingSystem& files, const media::FileEntry* folder = nullptr) {
  const auto entries = files.list(folder);
  const auto free = files.free_bytes();
  if (free.has_value()) {
    CHECK(*free <= 16 * kBlock);
  }
  std::set<std::uint64_t> seen;
  for (const auto& entry : entries) {
    const auto data = files.read(entry);
    CHECK(data.bytes.size() <= 16 * kBlock);
    if (entry.where == 0) {
      continue;
    }
    if (!seen.insert(entry.where).second) {
      continue;
    }
  }
}

} // namespace

TEST_CASE("Lynx directory cut short opens no volume", "[media][damage]") {
  auto image = lynx_image();
  image.resize(6 * kBlock);
  const auto files = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(image)));
  CHECK(files == nullptr);
}

TEST_CASE("Lynx record table cut short opens no volume", "[media][damage]") {
  auto image = lynx_image();
  image.resize(5 * kBlock);
  const auto files = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(image)));
  CHECK(files == nullptr);
}

TEST_CASE("Lynx indexed pointer past the end is damaged", "[media][damage]") {
  auto image = lynx_image();
  image[5 * kBlock + 2 * kRecord + 1] = 1;
  put_le32(image, 5 * kBlock + 2 * kRecord + 16, 8);
  put_le32(image, 8 * kBlock, 17);
  const auto files = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.size() <= kBlock);
  use_entries(*files);
}

TEST_CASE("Lynx longest lengths and zero blocks are rejected safely", "[media][damage]") {
  auto image = lynx_image();
  put_le32(image, 5 * kBlock + 2 * kRecord + 8, 0xFFFFFFFF);
  const auto longest = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(longest != nullptr);
  const auto entries = longest->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = longest->read(entries.front());
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.size() <= kBlock);

  image = lynx_image();
  put_le32(image, 12, 0);
  const auto zero = media::open_lynx_dos(std::make_shared<media::MemorySource>(std::move(image)));
  CHECK(zero == nullptr);
}
