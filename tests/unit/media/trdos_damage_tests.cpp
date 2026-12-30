// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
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

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kInfo = 8 * kSector;

void put(Bytes& image, std::size_t at, std::string_view text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    image.at(at + i) = static_cast<std::uint8_t>(text[i]);
  }
}

void put16(Bytes& image, std::size_t at, unsigned value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

Bytes blank() {
  return media::make_blank(*media::find_blank("trdos"), {});
}

void inspect(std::span<const std::uint8_t> image) {
  const auto source = std::make_shared<media::MemorySource>(Bytes(image.begin(), image.end()));
  const auto files = media::open_trdos(source);
  if (!files) {
    return;
  }
  const auto entries = files->list();
  const auto free = files->free_bytes();
  CHECK((!free || *free <= 65536 * kSector));
  for (const auto& entry : entries) {
    CHECK(entry.size <= 65280);
    const auto data = files->read(entry);
    CHECK(data.bytes.size() <= entry.size);
  }
}

} // namespace

TEST_CASE("TR-DOS image cut short before its sector-zero catalogue", "[media][damage]") {
  Bytes image = blank();
  image.resize(4095);
  const auto source = std::make_shared<media::MemorySource>(image);
  CHECK_FALSE(media::open_trdos(source));
}

TEST_CASE("TR-DOS catalogue with every byte FF is bounded", "[media][damage]") {
  Bytes image = blank();
  std::fill_n(image.begin(), 2048, std::uint8_t{0xFF});
  inspect(image);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_trdos(source);
  REQUIRE(files);
  const auto entries = files->list();
  CHECK(entries.size() == 128);
  for (const auto& entry : entries) {
    const auto data = files->read(entry);
    CHECK(data.bytes.size() <= entry.size);
  }
}

TEST_CASE("TR-DOS catalogue with every byte zero has no files", "[media][damage]") {
  Bytes image = blank();
  std::fill_n(image.begin(), 2048, std::uint8_t{0});
  inspect(image);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_trdos(source);
  REQUIRE(files);
  CHECK(files->list().empty());
}

TEST_CASE("TR-DOS control codes and empty names stay in plain text", "[media][damage]") {
  Bytes image = blank();
  put(image, 0, "\x01\x02\x03\x04\x05\x06\x07\x08");
  image[8] = 'C';
  put16(image, 9, 0);
  put16(image, 11, 1);
  image[13] = 1;
  image[14] = 16;
  image[15] = 0;
  inspect(image);

  image = blank();
  put(image, 0, "        ");
  image[8] = 'C';
  put16(image, 9, 0);
  put16(image, 11, 1);
  image[13] = 1;
  image[14] = 16;
  image[15] = 0;
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_trdos(source);
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].name == ".C");
  CHECK(files->read(entries[0]).bytes.size() == 1);
}

TEST_CASE("TR-DOS zero geometry fields make no volume", "[media][damage]") {
  Bytes image = blank();
  image[kInfo + 0xE3] = 0;
  image[kInfo + 0xE4] = 0;
  put16(image, kInfo + 0xE5, 0);
  CHECK_FALSE(media::open_trdos(std::make_shared<media::MemorySource>(image)));

  image = blank();
  image[kInfo + 0xE7] = 0;
  CHECK_FALSE(media::open_trdos(std::make_shared<media::MemorySource>(image)));
}

TEST_CASE("TR-DOS largest length count and sector fields stay bounded", "[media][damage]") {
  Bytes image = blank();
  put(image, 0, "MAX     ");
  image[8] = 'C';
  put16(image, 9, 65535);
  put16(image, 11, 65535);
  image[13] = 255;
  image[14] = 255;
  image[15] = 255;
  image[kInfo + 0xE4] = 128;
  put16(image, kInfo + 0xE5, 1);
  inspect(image);

  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_trdos(source);
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].size == 65280);
  const auto data = files->read(entries[0]);
  CHECK_FALSE(data.whole());
  CHECK(data.bytes.empty());
  CHECK_FALSE(data.problem.empty());
}
