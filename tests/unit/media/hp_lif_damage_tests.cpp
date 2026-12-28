// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;
using vitrine::media::FileEntry;
using vitrine::media::FilingSystem;
using vitrine::media::MemorySource;

void put_be16(Bytes& image, std::size_t at, std::uint16_t value) {
  image[at] = static_cast<std::uint8_t>(value >> 8);
  image[at + 1] = static_cast<std::uint8_t>(value);
}

void put_be32(Bytes& image, std::size_t at, std::uint32_t value) {
  image[at] = static_cast<std::uint8_t>(value >> 24);
  image[at + 1] = static_cast<std::uint8_t>(value >> 16);
  image[at + 2] = static_cast<std::uint8_t>(value >> 8);
  image[at + 3] = static_cast<std::uint8_t>(value);
}

void put_name(Bytes& image, std::size_t at, std::string_view name) {
  for (std::size_t i = 0; i < 10; ++i) {
    image[at + i] = i < name.size() ? static_cast<std::uint8_t>(name[i]) : ' ';
  }
}

Bytes hp_lif(std::uint32_t directory_sector, std::uint32_t directory_length) {
  constexpr std::size_t kSector = 256;
  Bytes image(100 * kSector, 0);
  put_be16(image, 0, 0x8000);
  put_name(image, 2, "TEST");
  put_be32(image, 8, directory_sector);
  put_be16(image, 12, 0);
  put_be16(image, 14, 0);
  put_be32(image, 16, directory_length);
  return image;
}

void add_hp_entry(Bytes& image, std::size_t at, std::string_view name, std::uint32_t first,
                  std::uint32_t length) {
  put_name(image, at, name);
  put_be16(image, at + 10, 0x0001);
  put_be32(image, at + 12, first);
  put_be32(image, at + 16, length);
  put_be16(image, at + 26, 0x8001);
}

void exercise(const FilingSystem& files) {
  (void)files.free_bytes();
  const auto top = files.list();
  for (const auto& file : top) {
    (void)files.read(file);
  }
}

} // namespace

TEST_CASE("HP LIF reads the HP-85's files, which have nines for a date", "[media]") {
  constexpr std::size_t kSector = 256;
  auto image = hp_lif(2, 14);
  add_hp_entry(image, 2 * kSector, "BLACKJ", 16, 3);
  put_be16(image, 2 * kSector + 10, 0xE022);
  std::fill_n(image.begin() + 2 * kSector + 20, 6, std::uint8_t{0x99});
  put_be16(image, 2 * kSector + 32 + 10, 0xFFFF);
  const auto files = vitrine::media::open_hp_lif(std::make_shared<MemorySource>(image));
  REQUIRE(files);
  const auto top = files->list();
  REQUIRE(top.size() == 1);
  CHECK(top[0].name == "BLACKJ");
  CHECK(top[0].kind == "HP-80 BASIC");
  CHECK(top[0].date.empty());
  CHECK(top[0].size == 3 * kSector);
}

TEST_CASE("HP LIF rejects a directory cut short", "[media][damage]") {
  auto image = hp_lif(20, 2);
  const auto source = std::make_shared<MemorySource>(Bytes(image.begin(), image.begin() + 21 * 256));
  const auto volume = vitrine::media::open_hp_lif(source);
  CHECK(volume == nullptr);
}

TEST_CASE("HP LIF rejects a file whose sector range is past the end", "[media][damage]") {
  auto image = hp_lif(2, 1);
  add_hp_entry(image, 2 * 256, "DATA", 99, 2);
  const auto source = std::make_shared<MemorySource>(Bytes(image.begin(), image.begin() + 100 * 256));
  const auto volume = vitrine::media::open_hp_lif(source);
  CHECK(volume == nullptr);
}

TEST_CASE("HP LIF rejects largest directory and sector numbers", "[media][damage]") {
  auto image = hp_lif(0xFFFFFFFF, 0xFFFFFFFF);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_hp_lif(source);
  CHECK(volume == nullptr);
}

TEST_CASE("HP LIF rejects control codes and empty names", "[media][damage]") {
  for (const auto name : {std::string_view("\x01" "BAD", 4), std::string_view("          ", 10)}) {
    auto image = hp_lif(2, 1);
    add_hp_entry(image, 2 * 256, name, 10, 1);
    std::fill(image.begin() + 10 * 256, image.begin() + 11 * 256, std::uint8_t{0x41});
    put_be16(image, 2 * 256 + 30, 0xFFFF);
    const auto source = std::make_shared<MemorySource>(image);
    const auto volume = vitrine::media::open_hp_lif(source);
    CHECK(volume == nullptr);
  }
}

TEST_CASE("HP LIF handles a directory made of FF bytes", "[media][damage]") {
  auto image = hp_lif(2, 1);
  std::fill(image.begin() + 2 * 256, image.begin() + 3 * 256, std::uint8_t{0xFF});
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_hp_lif(source);
  if (volume) {
    exercise(*volume);
  } else {
    CHECK(volume == nullptr);
  }
}

TEST_CASE("HP LIF handles a directory made of zero bytes", "[media][damage]") {
  auto image = hp_lif(2, 1);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_hp_lif(source);
  CHECK(volume == nullptr);
}

TEST_CASE("HP LIF rejects zero directory geometry", "[media][damage]") {
  auto image = hp_lif(0, 0);
  const auto source = std::make_shared<MemorySource>(image);
  const auto volume = vitrine::media::open_hp_lif(source);
  CHECK(volume == nullptr);
}
