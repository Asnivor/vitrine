// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBlock = 256;
constexpr std::size_t kEntry = 16;

void put_le16(Bytes& bytes, std::size_t at, std::uint64_t value) {
  bytes.at(at) = static_cast<std::uint8_t>(value);
  bytes.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
}

Bytes blank() {
  return media::make_blank(*media::find_blank("opd"), {});
}

std::unique_ptr<media::FilingSystem> open(const Bytes& image, std::vector<media::Range> bad = {}) {
  auto source = std::make_shared<media::MemorySource>(image, std::move(bad));
  return media::open_opus_dos(source);
}

void check_usable(media::FilingSystem& files) {
  const auto entries = files.list();
  CHECK(entries.size() < 100);
  for (const auto& entry : entries) {
    const auto data = files.read(entry);
    CHECK(data.bytes.size() < (static_cast<std::uint64_t>(1) << 20));
  }
  const auto free = files.free_bytes();
  if (free) {
    CHECK(*free < (static_cast<std::uint64_t>(1) << 30));
  }
}

Bytes image_with_file(std::string_view name, const Bytes& contents) {
  Bytes image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.opd"));
  (void)edit.add(0, "", {std::string(name), contents, {}, {}});
  return edit.image();
}

} // namespace

TEST_CASE("Opus Discovery directory cut before its end marker", "[media][damage]") {
  Bytes image = blank();
  put_le16(image, kBlock + 4, 1);

  const auto files = open(image);
  REQUIRE(files);
  check_usable(*files);
  CHECK(files->list().empty());
}

TEST_CASE("Opus Discovery directory with every byte FF", "[media][damage]") {
  Bytes image = blank();
  std::fill_n(image.begin() + kBlock, kBlock * 2, std::uint8_t{0xFF});

  const auto files = open(image);
  CHECK(files == nullptr);
}

TEST_CASE("Opus Discovery directory with every byte 00", "[media][damage]") {
  Bytes image = blank();
  std::fill_n(image.begin() + kBlock, kBlock * 2, std::uint8_t{0});

  const auto files = open(image);
  CHECK(files == nullptr);
}

TEST_CASE("Opus Discovery file start and end past the disk", "[media][damage]") {
  Bytes image = image_with_file("PAST", Bytes(300, 0x5A));
  const std::size_t at = kBlock + kEntry;
  put_le16(image, at + 2, 720);
  put_le16(image, at + 4, 720);

  const auto files = open(image);
  CHECK(files == nullptr);
}

TEST_CASE("Opus Discovery directory counts use their largest values", "[media][damage]") {
  Bytes image = blank();
  put_le16(image, kBlock + 4, 0xFFFF);

  const auto files = open(image);
  CHECK(files == nullptr);
}

TEST_CASE("Opus Discovery control codes and empty names", "[media][damage]") {
  Bytes image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.opd"));
  (void)edit.add(0, "", {"CONTROL", Bytes(20, 0x23), {}, {}});
  (void)edit.add(0, "", {"EMPTY", Bytes(20, 0x24), {}, {}});
  image = edit.image();

  const std::size_t first = kBlock + kEntry * 1;
  const std::size_t second = kBlock + kEntry * 2;
  for (std::size_t i = 0; i < 10; ++i) {
    image.at(first + 6 + i) = static_cast<std::uint8_t>(i == 0 ? 0x01 : 0x20);
    image.at(second + 6 + i) = std::uint8_t{' '};
  }

  auto files = open(image);
  REQUIRE(files);
  check_usable(*files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 2);
  CHECK(entries[0].name == "{01}");
  CHECK(entries[1].name.empty());
}
