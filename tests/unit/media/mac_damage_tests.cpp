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

constexpr std::uint64_t kInformation = 1024;
constexpr std::size_t kSector = 512;

void put_be16(std::vector<std::uint8_t>& image, std::size_t at, std::uint16_t value) {
  media::put_be16(image, at, value);
}

void put_be32(std::vector<std::uint8_t>& image, std::size_t at, std::uint32_t value) {
  media::put_be32(image, at, value);
}

void put_be16(std::uint8_t* record, std::size_t at, std::uint16_t value) {
  record[at] = static_cast<std::uint8_t>(value >> 8);
  record[at + 1] = static_cast<std::uint8_t>(value);
}

void put_be32(std::uint8_t* record, std::size_t at, std::uint32_t value) {
  put_be16(record, at, static_cast<std::uint16_t>(value >> 16));
  put_be16(record, at + 2, static_cast<std::uint16_t>(value));
}

void mfs_next(std::vector<std::uint8_t>& image, std::uint32_t block, std::uint32_t next) {
  const auto at = kInformation + 64 + block * 3 / 2;
  if ((block & 1) == 0) {
    image[at] = static_cast<std::uint8_t>(next >> 4);
    image[at + 1] = static_cast<std::uint8_t>((image[at + 1] & 0x0F) | ((next & 0x0F) << 4));
  } else {
    image[at] = static_cast<std::uint8_t>((image[at] & 0xF0) | (next >> 8));
    image[at + 1] = static_cast<std::uint8_t>(next);
  }
}

std::vector<std::uint8_t> mfs_image() {
  std::vector<std::uint8_t> image(4096, 0);
  put_be16(image, kInformation, 0xD2D7);
  put_be16(image, kInformation + 14, 3);
  put_be16(image, kInformation + 16, 2);
  put_be16(image, kInformation + 18, 20);
  put_be32(image, kInformation + 20, 512);
  put_be16(image, kInformation + 28, 2);
  put_be16(image, kInformation + 34, 10);
  image[kInformation + 36] = 0;

  auto& directory = image[3 * kSector];
  (void)directory;
  auto* d = image.data() + 3 * kSector;
  d[0] = 0x80;
  d[22] = 2;
  d[23] = 0;
  d[24] = 0;
  d[25] = 0;
  d[26] = 1;
  d[27] = 0;
  d[32] = 0;
  d[34] = 0;
  d[50] = 4;
  std::memcpy(d + 51, "DATA", 4);

  mfs_next(image, 2, 0);
  return image;
}

void use_entries(const media::FilingSystem& files) {
  const auto entries = files.list();
  const auto free = files.free_bytes();
  if (free.has_value()) {
    CHECK(*free <= 65536);
  }
  std::set<std::uint64_t> seen;
  for (const auto& entry : entries) {
    if (entry.folder) {
      continue;
    }
    if (!seen.insert(entry.where).second) {
      continue;
    }
    const auto data = files.read(entry);
    CHECK(data.bytes.size() <= 4096);
  }
}

std::vector<std::uint8_t> hfs_image() {
  std::vector<std::uint8_t> image(4096, 0);
  put_be16(image, kInformation, 0x4244);
  put_be32(image, kInformation + 20, 512);
  put_be16(image, kInformation + 28, 2);
  put_be16(image, kInformation + 18, 10);
  put_be16(image, kInformation + 34, 10);
  image[kInformation + 36] = 0;
  put_be32(image, kInformation + 130, 0);
  put_be32(image, kInformation + 146, 1024);
  put_be16(image, kInformation + 150, 1);
  put_be16(image, kInformation + 152, 2);

  auto* node = image.data() + 3 * kSector;
  put_be32(node, 24, 1);
  node += kSector;
  node[8] = 0xFF;
  put_be16(node, 10, 1);
  put_be16(node, 510, 14);
  put_be16(node, 508, 98);
  auto* record = node + 14;
  record[0] = 10;
  put_be32(record, 2, 2);
  record[6] = 4;
  std::memcpy(record + 7, "DATA", 4);
  auto* data = record + 12;
  data[0] = 2;
  put_be32(data, 20, 1);
  put_be32(data, 26, 256);
  put_be16(data, 74, 3);
  put_be16(data, 76, 1);
  return image;
}

} // namespace

TEST_CASE("MFS directory cut short is usable", "[media][damage]") {
  auto image = mfs_image();
  image.resize(4 * kSector);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  CHECK_FALSE(files->list().empty());
  use_entries(*files);
}

TEST_CASE("MFS allocation map cut short is reported", "[media][damage]") {
  auto image = mfs_image();
  put_be16(image, kInformation + 18, 4094);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  use_entries(*files);
}

TEST_CASE("MFS file data cut short is reported", "[media][damage]") {
  auto image = mfs_image();
  put_be16(image, kInformation + 28, 8);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.size() <= kSector);
  use_entries(*files);
}

TEST_CASE("MFS block chain that loops is damaged", "[media][damage]") {
  auto image = mfs_image();
  mfs_next(image, 2, 2);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  CHECK(data.problem.find("broken") != std::string::npos);
  use_entries(*files);
}

TEST_CASE("MFS block chain past the end is damaged", "[media][damage]") {
  auto image = mfs_image();
  mfs_next(image, 2, 4095);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  use_entries(*files);
}

TEST_CASE("MFS names and every byte directory fields are harmless", "[media][damage]") {
  auto image = mfs_image();
  auto* d = image.data() + 3 * kSector;
  d[50] = 1;
  d[51] = 0x01;
  const auto controls = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(controls != nullptr);
  const auto entries = controls->list();
  REQUIRE_FALSE(entries.empty());
  CHECK(entries.front().name == "{01}");

  auto zero = mfs_image();
  std::memset(zero.data() + 3 * kSector, 0, kSector);
  const auto zero_dir = media::open_mac(std::make_shared<media::MemorySource>(std::move(zero)));
  REQUIRE(zero_dir != nullptr);
  CHECK(zero_dir->list().empty());

  auto ff = mfs_image();
  std::memset(ff.data() + 3 * kSector, 0xFF, kSector);
  const auto ff_dir = media::open_mac(std::make_shared<media::MemorySource>(std::move(ff)));
  REQUIRE(ff_dir != nullptr);
  use_entries(*ff_dir);

  auto zero_block = mfs_image();
  put_be32(zero_block, kInformation + 20, 0);
  const auto zero_block_volume =
      media::open_mac(std::make_shared<media::MemorySource>(std::move(zero_block)));
  CHECK(zero_block_volume == nullptr);
}

TEST_CASE("HFS folder that has itself for a child is bounded", "[media][damage]") {
  auto image = hfs_image();
  auto* record = image.data() + 3 * kSector + kSector + 14;
  auto* data = record + 12;
  data[0] = 1;
  put_be32(image, 3 * kSector + kSector + 14 + 12 + 6, 2);
  const auto files = media::open_mac(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE(files != nullptr);
  const auto top = files->list();
  REQUIRE_FALSE(top.empty());
  media::FileEntry folder;
  for (const auto& entry : top) {
    if (entry.folder) {
      folder = entry;
      break;
    }
  }
  REQUIRE(folder.folder);
  const auto children = files->list(&folder);
  CHECK(children.size() <= 1);
  if (!children.empty()) {
    const auto child = files->read(children.front());
    CHECK(child.bytes.size() <= 4096);
  }
  use_entries(*files);
}

TEST_CASE("HFS longest file length and cut file data are damaged", "[media][damage]") {
  auto longest = hfs_image();
  put_be32(longest, 3 * kSector + kSector + 14 + 12 + 26, 0xFFFFFFFF);
  const auto longest_files = media::open_mac(std::make_shared<media::MemorySource>(std::move(longest)));
  REQUIRE(longest_files != nullptr);
  const auto entries = longest_files->list();
  for (const auto& entry : entries) {
    const auto part = longest_files->read(entry);
    CHECK(part.bytes.size() <= 4096);
  }

  auto short_image = hfs_image();
  put_be16(short_image, 3 * kSector + kSector + 14 + 12 + 74, 5);
  short_image.resize(5 * kSector);
  const auto short_files = media::open_mac(std::make_shared<media::MemorySource>(std::move(short_image)));
  if (short_files != nullptr) {
    use_entries(*short_files);
  }
}
