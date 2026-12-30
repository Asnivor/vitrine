// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;

void put(Bytes& image, std::size_t at, std::string_view text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    image.at(at + i) = static_cast<std::uint8_t>(text[i]);
  }
}

void put(Bytes& image, std::size_t at, std::initializer_list<unsigned> bytes) {
  for (const auto byte : bytes) {
    image.at(at++) = static_cast<std::uint8_t>(byte);
  }
}

Bytes blank() {
  return media::make_blank(*media::find_blank("ti99"), {});
}

void inspect(std::span<const std::uint8_t> image) {
  const auto source = std::make_shared<media::MemorySource>(Bytes(image.begin(), image.end()));
  const auto files = media::open_ti99_dos(source);
  if (!files) {
    return;
  }
  const auto entries = files->list();
  const auto free = files->free_bytes();
  CHECK((!free || *free <= image.size()));
  for (const auto& entry : entries) {
    CHECK(entry.size <= 65536);
    const auto data = files->read(entry);
    CHECK(data.bytes.size() <= entry.size);
  }
}

} // namespace

TEST_CASE("TI-99 DOS image cut short in its directory table", "[media][damage]") {
  Bytes image = blank();
  image.resize(kSector * 2 - 1);
  const auto source = std::make_shared<media::MemorySource>(image);
  CHECK_FALSE(media::open_ti99_dos(source));
}

TEST_CASE("TI-99 DOS directory points at a missing descriptor sector", "[media][damage]") {
  Bytes image(kSector * 2);
  put(image, 0, "BLANK     ");
  image[10] = 0x01;
  image[11] = 0x68;
  image[12] = 9;
  put(image, 13, "DSK");
  image[17] = 40;
  image[18] = 1;
  image[19] = 1;
  image[kSector] = 0;
  image[kSector + 1] = 2;
  const auto source = std::make_shared<media::MemorySource>(image);
  CHECK_FALSE(media::open_ti99_dos(source));
}

TEST_CASE("TI-99 DOS image cut short in its allocation map", "[media][damage]") {
  Bytes image = blank();
  image.resize(kSector * 3);
  inspect(image);
  const auto source = std::make_shared<media::MemorySource>(image);
  CHECK_FALSE(media::open_ti99_dos(source));
}

TEST_CASE("TI-99 DOS descriptor cluster limits and no room make no volume", "[media][damage]") {
  Bytes image = blank();
  put(image, kSector, {2, 0});
  put(image, 2 * kSector, "LARGE     ");
  image[2 * kSector + 12] = 0x01;
  image[2 * kSector + 14] = 0;
  image[2 * kSector + 15] = 16;
  image[2 * kSector + 28] = 255;
  image[2 * kSector + 29] = 0xFF;
  image[2 * kSector + 30] = 0xFF;
  const auto source = std::make_shared<media::MemorySource>(image);
  CHECK_FALSE(media::open_ti99_dos(source));

  image = blank();
  image[10] = 0;
  image[11] = 0;
  CHECK_FALSE(media::open_ti99_dos(std::make_shared<media::MemorySource>(image)));
}

TEST_CASE("TI-99 DOS all-FF and all-zero directories are bounded", "[media][damage]") {
  Bytes image = blank();
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kSector), kSector, std::uint8_t{0xFF});
  CHECK_FALSE(media::open_ti99_dos(std::make_shared<media::MemorySource>(image)));

  image = blank();
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kSector), kSector, std::uint8_t{0});
  inspect(image);
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_ti99_dos(source);
  REQUIRE(files);
  CHECK(files->list().empty());
}
