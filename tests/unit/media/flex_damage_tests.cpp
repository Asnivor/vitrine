// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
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

Bytes flex_blank() {
  const media::Blank* blank = media::find_blank("flex");
  REQUIRE(blank != nullptr);
  return media::make_blank(*blank, {});
}

std::shared_ptr<const media::MemorySource> source(const Bytes& bytes) {
  return std::make_shared<const media::MemorySource>(bytes);
}

void put_word(Bytes& bytes, std::size_t at, std::uint16_t value) {
  bytes[at] = static_cast<std::uint8_t>(value >> 8);
  bytes[at + 1] = static_cast<std::uint8_t>(value);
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

Bytes add_file() {
  Bytes bytes = flex_blank();
  media::ImageEdit edit(media::open_medium(bytes, "disk.dsk"));
  (void)edit.add(0, "", {"TEST.TXT", Bytes(504, 0x5A), "", ""});
  return edit.image();
}

} // namespace

TEST_CASE("FLEX damage: an image cut short in its directory is not used", "[media][damage]") {
  Bytes bytes = flex_blank();
  bytes.resize(5 * kSector);
  const auto files = media::open_flex(source(bytes));
  CHECK((files == nullptr || files->free_bytes() == 390 * kSector));
  if (files) {
    check_every_entry(*files);
  }
}

TEST_CASE("FLEX damage: a directory made of every FF byte has no entries", "[media][damage]") {
  Bytes bytes = flex_blank();
  const std::size_t directory = 4 * kSector;
  std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(directory),
            bytes.begin() + static_cast<std::ptrdiff_t>(directory + kSector), std::uint8_t{0xFF});
  bytes[directory] = 0;
  bytes[directory + 1] = 0;
  const auto files = media::open_flex(source(bytes));
  if (files) {
    check_every_entry(*files);
    CHECK(files->list().empty());
  } else {
    CHECK(files == nullptr);
  }
}

TEST_CASE("FLEX damage: a directory made of every zero byte has no entries", "[media][damage]") {
  Bytes bytes = flex_blank();
  const std::size_t directory = 4 * kSector;
  std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(directory),
            bytes.begin() + static_cast<std::ptrdiff_t>(directory + kSector), std::uint8_t{0});
  const auto files = media::open_flex(source(bytes));
  if (files) {
    check_every_entry(*files);
    CHECK(files->list().empty());
  } else {
    CHECK(files == nullptr);
  }
}

TEST_CASE("FLEX damage: control codes and empty names do not escape the reader", "[media][damage]") {
  Bytes bytes = flex_blank();
  const std::size_t entry = 4 * kSector + 16;
  bytes[entry] = 1;
  bytes[entry + 8] = 0;
  for (std::size_t i = 0; i < 8; ++i) {
    bytes[entry + i] = i < 3 ? static_cast<std::uint8_t>(i + 1) : std::uint8_t{0x20};
  }
  bytes[entry + 13] = 0;
  bytes[entry + 14] = 0;
  put_word(bytes, entry + 17, 0);
  const auto controlled = media::open_flex(source(bytes));
  CHECK((controlled == nullptr || controlled->free_bytes() != std::nullopt));
  if (controlled) {
    check_every_entry(*controlled);
  }

  std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(entry),
            bytes.begin() + static_cast<std::ptrdiff_t>(entry + 8), std::uint8_t{0x20});
  const auto empty = media::open_flex(source(bytes));
  CHECK((empty == nullptr || empty->free_bytes() != std::nullopt));
  if (empty) {
    check_every_entry(*empty);
  }
}

TEST_CASE("FLEX damage: a file whose data is cut short has missing bytes", "[media][damage]") {
  Bytes bytes = add_file();
  bytes.resize(10 * kSector);
  const std::size_t entry = 4 * kSector + 16;
  bytes[entry + 13] = 39;
  bytes[entry + 14] = 10;
  put_word(bytes, entry + 17, 1);
  const auto files = media::open_flex(source(bytes));
  if (!files) {
    return;
  }
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  const media::FileData data = files->read(entries.front());
  CHECK_FALSE(data.whole());
  CHECK((!data.bad.empty() || !data.problem.empty()));
  check_every_entry(*files);
}

TEST_CASE("FLEX damage: largest counts and zero geometry fields give no volume", "[media][damage]") {
  Bytes counts = flex_blank();
  const std::size_t entry = 4 * kSector + 16;
  counts[entry] = 1;
  for (std::size_t i = entry + 1; i < entry + 8; ++i) {
    counts[i] = static_cast<std::uint8_t>('A');
  }
  counts[entry + 13] = 0xFF;
  counts[entry + 14] = 0xFF;
  put_word(counts, entry + 17, 0xFFFF);
  CHECK(media::open_flex(source(counts)) == nullptr);

  Bytes bytes = flex_blank();
  bytes[2 * kSector + 38] = 0;
  CHECK(media::open_flex(source(bytes)) == nullptr);
  bytes = flex_blank();
  bytes[2 * kSector + 39] = 0;
  CHECK(media::open_flex(source(bytes)) == nullptr);
}
