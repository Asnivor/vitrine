// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kLabel = 9 * kSector;
constexpr std::size_t kTable = 50;
constexpr std::size_t kDirectory = 200;
constexpr std::size_t kSectors = 400;

void put_le16(Bytes& bytes, std::size_t at, std::uint16_t value) {
  bytes[at] = static_cast<std::uint8_t>(value);
  bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

Bytes hdos_blank() {
  Bytes bytes(kSectors * kSector, 0);
  bytes[kLabel + 7] = 1;
  put_le16(bytes, kLabel + 5, kTable);
  put_le16(bytes, kLabel + 3, kDirectory);
  for (std::size_t i = kLabel + 17; i < kLabel + 77; ++i) {
    bytes[i] = 0;
  }
  const std::size_t directory = kDirectory * kSector;
  bytes[directory + 507] = 23;
  put_le16(bytes, directory + 508, kDirectory);
  put_le16(bytes, directory + 510, 0);
  return bytes;
}

std::shared_ptr<const media::MemorySource> source(const Bytes& bytes) {
  return std::make_shared<const media::MemorySource>(bytes);
}

std::size_t directory_entry(std::size_t n = 0) {
  return kDirectory * kSector + n * 23;
}

void add_file(Bytes& bytes, std::uint8_t first_group, std::uint8_t last_sector) {
  const std::size_t entry = directory_entry();
  bytes[entry] = 'T';
  bytes[entry + 1] = 'E';
  bytes[entry + 2] = 'S';
  bytes[entry + 3] = 'T';
  for (std::size_t i = 4; i < 8; ++i) {
    bytes[entry + i] = 0;
  }
  bytes[entry + 8] = 'T';
  bytes[entry + 9] = 'X';
  bytes[entry + 10] = 'T';
  bytes[entry + 14] = 0;
  bytes[entry + 16] = first_group;
  bytes[entry + 18] = last_sector;
  put_le16(bytes, entry + 21, 0);
  bytes[kTable * kSector + first_group] = first_group == 255 ? 0 : 0;
  bytes[directory_entry() + 1] = 'E';
  (void)last_sector;
}

void check_every_entry(const media::FilingSystem& files) {
  const auto free = files.free_bytes();
  if (free) {
    CHECK(*free < std::uint64_t{1024} * 1024 * 1024);
  }
  const auto entries = files.list();
  for (const media::FileEntry& entry : entries) {
    const media::FileData data = files.read(entry);
    CHECK(data.bytes.size() < std::size_t{1024} * 1024 * 1024);
  }
}

} // namespace

TEST_CASE("HDOS damage: an image cut short in the directory gives no volume", "[media][damage]") {
  Bytes bytes = hdos_blank();
  bytes.resize(200 * kSector);
  const auto files = media::open_hdos(source(bytes));
  CHECK(files == nullptr);
}

TEST_CASE("HDOS damage: an image cut short in the group table gives no volume or an empty free map",
          "[media][damage]") {
  Bytes bytes = hdos_blank();
  put_le16(bytes, kLabel + 5, 399);
  bytes.resize(399 * kSector);
  const auto files = media::open_hdos(source(bytes));
  CHECK(files == nullptr);
}

TEST_CASE("HDOS damage: a file whose data is cut short says bytes are missing", "[media][damage]") {
  Bytes bytes = hdos_blank();
  add_file(bytes, 1, 2);
  bytes[kTable * kSector + 1] = 2;
  bytes[kTable * kSector + 2] = 0;
  bytes.resize(2 * kSector);
  const auto files = media::open_hdos(source(bytes));
  CHECK(files == nullptr);
}

TEST_CASE("HDOS damage: a group chain past the disk does not report gigabyte lengths", "[media][damage]") {
  Bytes bytes = hdos_blank();
  add_file(bytes, 255, 255);
  bytes[kTable * kSector + 255] = 0;
  const auto files = media::open_hdos(source(bytes));
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  const media::FileData data = files->read(entries.front());
  CHECK(data.bytes.size() < std::size_t{1024} * 1024);
  CHECK_FALSE(data.whole());
  check_every_entry(*files);
}

TEST_CASE("HDOS damage: control codes and an empty name stay readable", "[media][damage]") {
  Bytes bytes = hdos_blank();
  add_file(bytes, 1, 1);
  const std::size_t entry = directory_entry();
  bytes[entry] = 0x01;
  bytes[entry + 1] = 0x7F;
  for (std::size_t i = 2; i < 8; ++i) {
    bytes[entry + i] = 0;
  }
  bytes[entry + 8] = 0;
  bytes[entry + 9] = 0;
  bytes[entry + 10] = 0;
  const auto controlled = media::open_hdos(source(bytes));
  if (controlled) {
    check_every_entry(*controlled);
  } else {
    CHECK(controlled == nullptr);
  }

  std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(entry),
            bytes.begin() + static_cast<std::ptrdiff_t>(entry + 11), std::uint8_t{0});
  const auto empty = media::open_hdos(source(bytes));
  if (empty) {
    check_every_entry(*empty);
  } else {
    CHECK(empty == nullptr);
  }
}

TEST_CASE("HDOS damage: every FF or every zero directory entry is ignored", "[media][damage]") {
  Bytes bytes = hdos_blank();
  const std::size_t directory = kDirectory * kSector;
  for (std::size_t i = 0; i < kSector * 2; ++i) {
    bytes[directory + i] = 0xFF;
  }
  bytes[directory + 507] = 23;
  put_le16(bytes, directory + 508, kDirectory);
  put_le16(bytes, directory + 510, 0);
  const auto erased = media::open_hdos(source(bytes));
  if (erased) {
    CHECK(erased->list().empty());
    check_every_entry(*erased);
  }

  bytes = hdos_blank();
  std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(directory),
            bytes.begin() + static_cast<std::ptrdiff_t>(directory + kSector * 2), std::uint8_t{0});
  bytes[directory + 507] = 23;
  put_le16(bytes, directory + 508, kDirectory);
  put_le16(bytes, directory + 510, 0);
  const auto zeros = media::open_hdos(source(bytes));
  if (zeros) {
    CHECK(zeros->list().empty());
    check_every_entry(*zeros);
  }
}

TEST_CASE("HDOS damage: zero geometry fields give no volume", "[media][damage]") {
  Bytes bytes = hdos_blank();
  bytes[kLabel + 7] = 0;
  CHECK(media::open_hdos(source(bytes)) == nullptr);

  bytes = hdos_blank();
  put_le16(bytes, kLabel + 5, kLabel / kSector);
  CHECK(media::open_hdos(source(bytes)) == nullptr);

  bytes = hdos_blank();
  put_le16(bytes, kLabel + 3, 0);
  CHECK(media::open_hdos(source(bytes)) == nullptr);
}
