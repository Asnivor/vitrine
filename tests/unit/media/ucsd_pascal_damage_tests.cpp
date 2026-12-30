// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/create/blank.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBlock = 512;

void put_le16(Bytes& image, std::size_t at, unsigned value) {
  image.at(at) = static_cast<std::uint8_t>(value);
  image.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
}

Bytes blank() {
  const auto* format = media::find_blank("ucsd");
  REQUIRE(format != nullptr);
  return media::make_blank(*format, {});
}

void exercise(const media::FilingSystem& files) {
  const auto free = files.free_bytes();
  CHECK((free.has_value() == false || *free <= 280 * kBlock));
  const auto entries = files.list();
  for (const auto& entry : entries) {
    const auto data = files.read(entry);
    CHECK(data.bytes.size() <= 280 * kBlock);
  }
}

void exercise_medium(const media::Medium& medium) {
  if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
    return;
  }
  exercise(*medium.volumes[0].files);
}

void put_file_entry(Bytes& image, unsigned first, unsigned end, unsigned kind, std::string_view name,
                    unsigned last_bytes) {
  put_le16(image, 2 * kBlock + 26, first);
  put_le16(image, 2 * kBlock + 28, end);
  put_le16(image, 2 * kBlock + 30, kind);
  image[2 * kBlock + 32] = static_cast<std::uint8_t>(name.size());
  for (std::size_t i = 0; i < name.size(); ++i) {
    image[2 * kBlock + 33 + i] = static_cast<std::uint8_t>(name[i]);
  }
  put_le16(image, 2 * kBlock + 48, last_bytes);
  put_le16(image, 2 * kBlock + 16, 1);
}

} // namespace

TEST_CASE("UCSD directory cut short before a complete volume", "[media][damage]") {
  Bytes image = blank();
  image.resize(4 * kBlock);

  const auto medium = media::open_medium(image, "damaged.po");
  exercise_medium(medium);
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("UCSD file data cut short is reported as damaged", "[media][damage]") {
  Bytes image = blank();
  put_le16(image, 2 * kBlock + 14, 280);
  put_le16(image, 2 * kBlock + 16, 1);
  put_file_entry(image, 6, 10, 5, "DATA", 512);

  std::vector<media::Range> bad;
  bad.push_back({9 * kBlock, kBlock});
  const auto source = std::make_shared<media::MemorySource>(image, std::move(bad));
  auto files = media::open_ucsd_pascal(source);
  REQUIRE(files);
  exercise(*files);

  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].name == "DATA");
  const auto data = files->read(entries[0]);
  CHECK_FALSE(data.whole());
  CHECK_FALSE(data.bad.empty());
  CHECK(data.bytes.size() == 2048);
}

TEST_CASE("UCSD largest file count and entry fields give no useable volume", "[media][damage]") {
  Bytes image = blank();
  put_le16(image, 2 * kBlock + 16, 65535);
  put_le16(image, 2 * kBlock + 26, 65535);
  put_le16(image, 2 * kBlock + 28, 65535);
  put_le16(image, 2 * kBlock + 30, 65535);
  image[2 * kBlock + 32] = 255;
  put_le16(image, 2 * kBlock + 48, 65535);

  const auto medium = media::open_medium(image, "damaged.po");
  exercise_medium(medium);
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("UCSD names contain control codes or are empty", "[media][damage]") {
  Bytes control = blank();
  put_le16(control, 2 * kBlock + 16, 1);
  put_file_entry(control, 6, 7, 5, "\x01", 512);
  CHECK(media::open_ucsd_pascal(std::make_shared<media::MemorySource>(control)) == nullptr);

  Bytes empty = blank();
  put_le16(empty, 2 * kBlock + 16, 1);
  put_file_entry(empty, 6, 7, 5, "", 512);
  CHECK(media::open_ucsd_pascal(std::make_shared<media::MemorySource>(empty)) == nullptr);
}

TEST_CASE("UCSD directory full of FF bytes gives no volume", "[media][damage]") {
  Bytes image = blank();
  for (std::size_t i = 2 * kBlock; i < 6 * kBlock; ++i) {
    image[i] = 0xFF;
  }

  const auto medium = media::open_medium(image, "damaged.po");
  exercise_medium(medium);
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("UCSD directory full of zero bytes gives no volume", "[media][damage]") {
  Bytes image = blank();
  for (std::size_t i = 2 * kBlock; i < 6 * kBlock; ++i) {
    image[i] = 0;
  }

  const auto medium = media::open_medium(image, "damaged.po");
  exercise_medium(medium);
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("UCSD zero first block and total block fields give no volume", "[media][damage]") {
  Bytes first = blank();
  put_le16(first, 2 * kBlock + 2, 0);
  CHECK(media::open_ucsd_pascal(std::make_shared<media::MemorySource>(first)) == nullptr);

  Bytes total = blank();
  put_le16(total, 2 * kBlock + 14, 0);
  CHECK(media::open_ucsd_pascal(std::make_shared<media::MemorySource>(total)) == nullptr);
}
