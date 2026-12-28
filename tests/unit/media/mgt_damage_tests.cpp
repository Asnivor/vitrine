// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kTrack = 10 * 512;
constexpr std::size_t kSector = 512;

std::size_t entry_at(std::size_t index) {
  return (index / 20) * kTrack + (index / 2 % 10) * kSector + (index % 2) * 256;
}

void put_le16(Bytes& image, std::size_t at, std::uint16_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

Bytes mgt_file(std::size_t size = 700) {
  Bytes image = media::make_blank(*media::find_blank("plusd"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.mgt"));
  (void)edit.add(0, "", {"DATA", Bytes(size, 0x5A), "CODE 32768", {}});
  return edit.image();
}

void make_code_entry(Bytes& image, std::uint16_t sectors = 2) {
  const std::size_t at = entry_at(0);
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), 256, std::uint8_t{0});
  image[at] = 4;
  std::copy_n("DATA      ", 10, image.begin() + static_cast<std::ptrdiff_t>(at + 1));
  image[at + 11] = static_cast<std::uint8_t>(sectors >> 8);
  image[at + 12] = static_cast<std::uint8_t>(sectors);
  image[at + 13] = 4;
  image[at + 14] = 1;
  put_le16(image, at + 212, 700);
  put_le16(image, at + 214, 32768);
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(at + 15),
                    image.begin() + static_cast<std::ptrdiff_t>(at + 210), std::uint8_t{0});
  std::copy_n("DATA      ", 10, image.begin() + static_cast<std::ptrdiff_t>(at + 220));
}

void exercise(const Bytes& image) {
  const auto source = std::make_shared<media::MemorySource>(image);
  const auto files = media::open_mgt(source, true);
  if (!files) {
    return;
  }
  const auto free = files->free_bytes();
  REQUIRE(free);
  CHECK(*free <= static_cast<std::uint64_t>(1600) * 510);
  const auto list = files->list();
  for (const auto& file : list) {
    (void)files->read(file);
  }
}

} // namespace

TEST_CASE("MGT damage: an image cut short in the directory gives no volume", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("plusd"), {});
  image.resize(39 * 2 * kSector);
  CHECK(media::open_mgt(std::make_shared<media::MemorySource>(image), true) == nullptr);
}

TEST_CASE("MGT damage: an unreadable directory is usable or absent", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("plusd"), {});
  const auto source =
      std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{0, 4 * kTrack}});
  const auto files = media::open_mgt(source, true);
  if (files) {
    const auto list = files->list();
    CHECK(list.empty());
    const auto free = files->free_bytes();
    REQUIRE(free);
  }
}

TEST_CASE("MGT damage: a cut sector map leaves no crash", "[media][damage]") {
  Bytes image = mgt_file();
  make_code_entry(image);
  const auto at = entry_at(0);
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at + 15), 195, std::uint8_t{0});
  exercise(image);
}

TEST_CASE("MGT damage: largest counts and hostile names stay bounded", "[media][damage]") {
  Bytes image = mgt_file();
  make_code_entry(image, 0xFFFF);
  const std::size_t at = entry_at(0);
  image[at + 1] = 0;
  image[at + 2] = 0x01;
  image[at + 3] = 0x7F;
  exercise(image);

  for (std::size_t n = 0; n < 80; ++n) {
    const std::size_t entry = entry_at(n);
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(entry), 256, std::uint8_t{0xFF});
  }
  exercise(image);

  std::fill(image.begin(), image.end(), std::uint8_t{0});
  exercise(image);

  image = media::make_blank(*media::find_blank("plusd"), {});
  image[0] = 4;
  image[12] = 0;
  image[13] = 0;
  image[14] = 0;
  exercise(image);
}
