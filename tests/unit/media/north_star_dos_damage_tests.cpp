// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 512;
constexpr std::size_t kDirectory = 4 * kSector;
constexpr std::size_t kDiskSectors = 350;

void put_word(Bytes& image, std::size_t at, std::uint16_t value) {
  image.at(at) = static_cast<std::uint8_t>(value);
  image.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
}

void entry(Bytes& image, std::size_t at, std::string_view name, std::uint16_t start, std::uint16_t length,
           std::uint8_t type = 0x81) {
  for (std::size_t i = 0; i < 8; ++i) {
    image.at(at + i) = i < name.size() ? static_cast<std::uint8_t>(name[i]) : static_cast<std::uint8_t>(' ');
  }
  put_word(image, at + 8, start);
  put_word(image, at + 10, length);
  image.at(at + 12) = type;
}

void check_safe(const Medium& medium) {
  if (medium.volumes.empty()) {
    return;
  }
  for (const auto& volume : medium.volumes) {
    if (!volume.files) {
      continue;
    }
    const auto free = volume.files->free_bytes();
    if (free) {
      CHECK(*free <= kDiskSectors * kSector);
    }
    for (const auto& file : volume.files->list()) {
      CHECK(file.size <= kDiskSectors * kSector);
      try {
        const auto read = volume.files->read(file);
        CHECK(read.bytes.size() <= kDiskSectors * kSector);
        if (read.bytes.size() < file.size) {
          CHECK((read.problem.empty() == false || read.bad.empty() == false));
        }
      } catch (const std::runtime_error&) {
      }
    }
  }
}

} // namespace

TEST_CASE("North Star DOS directory cut short", "[media][damage]") {
  const auto* blank = find_blank("northstar");
  REQUIRE(blank != nullptr);
  Bytes image = make_blank(*blank, {});
  image.resize(kDirectory - 1);

  const auto medium = open_medium(std::move(image), "cut.nsi");
  CHECK(medium.volumes.empty());
}

TEST_CASE("North Star DOS file data cut short at the image end", "[media][damage]") {
  const auto* blank = find_blank("northstar");
  REQUIRE(blank != nullptr);
  Bytes image = make_blank(*blank, {});
  entry(image, 16, "CUT", 348, 349);

  const auto medium = open_medium(std::move(image), "cut-file.nsi");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  const auto& files = *medium.volumes[0].files;
  const auto list = files.list();
  REQUIRE(list.size() == 1);
  CHECK(list[0].size == 349 * kSector);
  const auto read = files.read(list[0]);
  CHECK(read.bytes.size() == 2 * kSector);
  CHECK_FALSE(read.problem.empty());
  check_safe(medium);
}

} // namespace vitrine::media
