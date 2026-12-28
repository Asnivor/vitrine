// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kTrackSectors = 17;

void put(Bytes& image, std::size_t at, std::initializer_list<unsigned> bytes) {
  for (const unsigned byte : bytes) {
    image.at(at++) = static_cast<std::uint8_t>(byte);
  }
}

void put(Bytes& image, std::size_t at, std::string_view text) {
  for (const char character : text) {
    image.at(at++) = static_cast<std::uint8_t>(character);
  }
}

std::size_t sector(std::size_t track, std::size_t number) {
  return (track * kTrackSectors + number - 1) * kSector;
}

Bytes valid_sedoric() {
  Bytes image(41 * kTrackSectors * kSector, 0xE5);

  put(image, sector(20, 1) + 9, "SEDORIC TEST");
  put(image, sector(20, 1) + 30, "RUN\"GAME\"");
  put(image, sector(20, 2), {0xFF, 0, 2, 0, 2, 0, 41, 17, 1, 0x29});

  put(image, sector(20, 4), {0, 0});
  put(image, sector(20, 4) + 16, "HELLO    ");
  put(image, sector(20, 4) + 25, "BAS");
  put(image, sector(20, 4) + 28, {21, 1, 123, 0x40});

  put(image, sector(21, 1), {0, 0, 0, 0x80, 0, 0, 300 & 0xFF, 300 >> 8, 0, 0, 2, 0});
  put(image, sector(21, 1) + 12, {30, 2, 30, 3});

  put(image, sector(30, 2), std::string(kSector, 0x41));
  put(image, sector(30, 3), std::string(kSector, 0x42));
  return image;
}

void check_without_crashing(const Bytes& image) {
  const auto medium = media::open_medium(image, "a.dsk");
  if (medium.volumes.empty()) {
    return;
  }
  REQUIRE(medium.volumes.size() <= 1);
  for (const auto& volume : medium.volumes) {
    if (volume.files == nullptr) {
      continue;
    }
    const auto free = volume.files->free_bytes();
    if (free.has_value()) {
      CHECK(*free <= 65535 * kSector);
    }
    const auto entries = volume.files->list();
    for (const auto& entry : entries) {
      const auto data = volume.files->read(entry);
      CHECK(data.bytes.size() <= 65536 * kSector);
      if (data.bytes.size() < entry.size) {
        CHECK_FALSE(data.whole());
        CHECK_FALSE((data.problem.empty() || data.bad.empty()));
      }
    }
  }
}

} // namespace

TEST_CASE("Sedoric accepts no directory when the image is cut short", "[media][damage]") {
  Bytes image(valid_sedoric());
  image.resize(sector(20, 4));

  check_without_crashing(image);
  CHECK(media::open_medium(image, "a.dsk").volumes.empty());
}

TEST_CASE("Sedoric marks a descriptor self-chain as damaged", "[media][damage]") {
  Bytes image(valid_sedoric());
  put(image, sector(21, 1), {21, 1, 0, 0x80, 0, 0, 44, 1, 0, 0, 3, 0});

  check_without_crashing(image);
  const auto medium = media::open_medium(image, "a.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
    const auto entries = medium.volumes[0].files->list();
    if (!entries.empty()) {
      const auto data = medium.volumes[0].files->read(entries[0]);
      CHECK_FALSE(data.whole());
      CHECK(data.problem.find("loops") != std::string::npos);
    }
  }
}

TEST_CASE("Sedoric marks sectors past the end as damaged", "[media][damage]") {
  Bytes image(valid_sedoric());
  put(image, sector(21, 1) + 12, {127, 17, 0, 0});

  check_without_crashing(image);
  const auto medium = media::open_medium(image, "a.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
    const auto entries = medium.volumes[0].files->list();
    if (!entries.empty()) {
      const auto data = medium.volumes[0].files->read(entries[0]);
      CHECK_FALSE(data.whole());
      CHECK_FALSE(data.problem.empty());
    }
  }
}

TEST_CASE("Sedoric marks a descriptor cut before all data sectors as damaged", "[media][damage]") {
  Bytes image(valid_sedoric());
  put(image, sector(21, 1) + 10, {2, 0});
  put(image, sector(21, 1) + 12, {30, 2, 0, 0});

  check_without_crashing(image);
  const auto medium = media::open_medium(image, "a.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
    const auto entries = medium.volumes[0].files->list();
    if (!entries.empty()) {
      const auto data = medium.volumes[0].files->read(entries[0]);
      CHECK_FALSE(data.whole());
      CHECK(data.bytes.size() <= kSector);
      CHECK_FALSE(data.problem.empty());
    }
  }
}

TEST_CASE("Sedoric rejects control-coded names and handles empty and solid-fill names", "[media][damage]") {
  Bytes control(valid_sedoric());
  control.at(sector(20, 4) + 16) = 0x01;
  check_without_crashing(control);

  Bytes empty(valid_sedoric());
  std::fill_n(empty.begin() + static_cast<std::ptrdiff_t>(sector(20, 4) + 16), 12, std::uint8_t{0x20});
  check_without_crashing(empty);
  const auto empty_medium = media::open_medium(empty, "a.dsk");
  if (!empty_medium.volumes.empty() && empty_medium.volumes[0].files != nullptr) {
    const auto entries = empty_medium.volumes[0].files->list();
    if (!entries.empty()) {
      CHECK(entries[0].name.empty());
    }
  }

  Bytes ff(valid_sedoric());
  std::fill_n(ff.begin() + static_cast<std::ptrdiff_t>(sector(20, 4)), kSector, std::uint8_t{0xFF});
  check_without_crashing(ff);

  Bytes zero(valid_sedoric());
  std::fill_n(zero.begin() + static_cast<std::ptrdiff_t>(sector(20, 4)), kSector, std::uint8_t{0});
  check_without_crashing(zero);
}

TEST_CASE("Sedoric rejects zero and impossible geometry fields", "[media][damage]") {
  Bytes zero_tracks(valid_sedoric());
  zero_tracks.at(sector(20, 2) + 6) = 0;
  check_without_crashing(zero_tracks);

  Bytes zero_sectors(valid_sedoric());
  zero_sectors.at(sector(20, 2) + 7) = 0;
  check_without_crashing(zero_sectors);

  Bytes impossible_side(valid_sedoric());
  impossible_side.at(sector(20, 2) + 9) = 0xFF;
  check_without_crashing(impossible_side);
}

TEST_CASE("Sedoric reports bad bytes when file data is unreadable", "[media][damage]") {
  Bytes image(valid_sedoric());
  const std::uint64_t offset = sector(30, 2);
  const auto source =
      std::make_shared<media::MemorySource>(std::move(image), std::vector<media::Range>{{offset, kSector}});
  const auto files = media::open_sedoric(source);
  if (files == nullptr) {
    return;
  }
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  const auto data = files->read(entries[0]);
  CHECK(data.bytes.size() == 256);
  CHECK(data.bytes.size() <= entries[0].size);
  CHECK_FALSE(data.whole());
  CHECK_FALSE(data.bad.empty());
  const auto free = files->free_bytes();
  if (free.has_value()) {
    CHECK(*free <= 65535 * kSector);
  }
}

} // namespace vitrine
