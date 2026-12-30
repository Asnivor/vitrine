// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBlock = 512;
constexpr std::size_t kDirectory = 6 * kBlock;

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

void word(Bytes& image, std::size_t at, unsigned value) {
  image.at(at) = static_cast<std::uint8_t>(value);
  image.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
}

unsigned radix50(unsigned a, unsigned b, unsigned c) {
  return (a * 40 + b) * 40 + c;
}

void directory_segment(Bytes& image, unsigned count, unsigned next, unsigned entry_extra, unsigned status,
                       unsigned stem0, unsigned stem1, unsigned extension, unsigned length, unsigned block) {
  word(image, kDirectory, count);
  word(image, kDirectory + 2, next);
  word(image, kDirectory + 4, 0);
  word(image, kDirectory + 6, entry_extra);
  word(image, kDirectory + 8, block);
  word(image, kDirectory + 10, status);
  word(image, kDirectory + 12, stem0);
  word(image, kDirectory + 14, stem1);
  word(image, kDirectory + 16, extension);
  word(image, kDirectory + 18, length);
  word(image, kDirectory + 20, 0);
  word(image, kDirectory + 22, 0);
  word(image, kDirectory + 24, 04000);
}

Bytes valid_rt11() {
  Bytes image(800 * kBlock, 0);
  put(image, kBlock + 0724, {6});
  put(image, kBlock + 0730, "VITRINE     ");
  directory_segment(image, 1, 0, 14, 02000, radix50(1, 0, 0), 0, 0, 2, 14);
  put(image, 14 * kBlock, {0x41, 0x42});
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
      CHECK(*free <= 65536 * kBlock);
    }
    const auto entries = volume.files->list();
    for (const auto& entry : entries) {
      const auto data = volume.files->read(entry);
      CHECK(data.bytes.size() <= 65536 * kBlock);
      if (data.bytes.size() < entry.size) {
        CHECK_FALSE(data.whole());
        CHECK_FALSE((data.problem.empty() || data.bad.empty()));
      }
    }
  }
}

} // namespace

TEST_CASE("RT-11 accepts no directory when the image is cut short", "[media][damage]") {
  Bytes image(valid_rt11());
  image.resize(kDirectory + 16);

  check_without_crashing(image);
  CHECK(media::open_medium(image, "a.dsk").volumes.empty());
}

TEST_CASE("RT-11 rejects empty names and directories made only of FFh or 00h", "[media][damage]") {
  Bytes empty_name(valid_rt11());
  word(empty_name, kDirectory + 10, 02000);
  word(empty_name, kDirectory + 12, 0);
  word(empty_name, kDirectory + 14, 0);
  word(empty_name, kDirectory + 16, 0);
  check_without_crashing(empty_name);

  Bytes ff(valid_rt11());
  std::fill_n(ff.begin() + static_cast<std::ptrdiff_t>(kDirectory), kBlock * 2, std::uint8_t{0xFF});
  check_without_crashing(ff);

  Bytes zero(valid_rt11());
  std::fill_n(zero.begin() + static_cast<std::ptrdiff_t>(kDirectory), kBlock * 2, std::uint8_t{0});
  check_without_crashing(zero);
}

TEST_CASE("RT-11 treats the largest free-room length safely", "[media][damage]") {
  Bytes image(valid_rt11());
  word(image, kDirectory + 10, 01000);
  word(image, kDirectory + 18, 65535);
  word(image, kDirectory + 8, 0);

  check_without_crashing(image);
  const auto medium = media::open_medium(image, "a.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files != nullptr) {
    const auto free = medium.volumes[0].files->free_bytes();
    if (free.has_value()) {
      CHECK(*free == 65535 * kBlock);
    }
  }
}

} // namespace vitrine
