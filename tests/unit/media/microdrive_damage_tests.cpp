// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kLength = 543;
constexpr std::size_t kDescriptor = 15;
constexpr std::size_t kData = 30;
constexpr std::size_t kRecord = 512;

std::uint8_t sum_of(std::span<const std::uint8_t> bytes) {
  unsigned sum = 0;
  for (const auto byte : bytes) {
    sum = (sum + byte) % 255;
  }
  return static_cast<std::uint8_t>(sum);
}

void put_descriptor(Bytes& image, std::size_t sector, std::uint8_t flags, std::uint8_t record,
                    std::uint16_t length, std::string_view name) {
  const auto at = sector * kLength + kDescriptor;
  image.at(at) = flags;
  image.at(at + 1) = record;
  image.at(at + 2) = static_cast<std::uint8_t>(length);
  image.at(at + 3) = static_cast<std::uint8_t>(length >> 8);
  for (std::size_t i = 0; i < 10; ++i) {
    image.at(at + 4 + i) = i < name.size() ? static_cast<std::uint8_t>(name[i]) : static_cast<std::uint8_t>(' ');
  }
  image.at(at + 14) = sum_of(std::span(image).subspan(at, 14));
  image.at(sector * kLength + kLength - 1) = sum_of(std::span(image).subspan(sector * kLength + kData, kRecord));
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
      CHECK(*free <= 254 * kRecord);
    }
    for (const auto& file : volume.files->list()) {
      CHECK(file.size <= 256 * kRecord);
      try {
        const auto read = volume.files->read(file);
        CHECK(read.bytes.size() <= 256 * kRecord);
        if (read.bytes.size() < file.size) {
          CHECK((read.problem.empty() == false || read.bad.empty() == false));
        }
      } catch (const std::runtime_error&) {
      }
    }
  }
}

} // namespace

TEST_CASE("ZX Microdrive cut short before a directory sector", "[media][damage]") {
  const auto* blank = find_blank("mdr");
  REQUIRE(blank != nullptr);
  Bytes image = make_blank(*blank, {});
  REQUIRE(image.size() == 254 * kLength + 1);
  image.resize(9 * kLength + 1);

  const auto medium = open_medium(std::move(image), "cut.mdr");
  CHECK((medium.volumes.empty() || medium.volumes[0].files));
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    check_safe(medium);
  }
}

TEST_CASE("ZX Microdrive descriptor has its largest record number", "[media][damage]") {
  const auto* blank = find_blank("mdr");
  REQUIRE(blank != nullptr);
  Bytes image = make_blank(*blank, {});
  image.resize(10 * kLength + 1);
  put_descriptor(image, 0, 2, 255, kRecord, "MAX");

  const auto medium = open_medium(std::move(image), "large.mdr");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto& files = *medium.volumes[0].files;
    const auto list = files.list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].size <= 256 * kRecord);
    const auto read = files.read(list[0]);
    CHECK_FALSE(read.whole());
    CHECK(read.bytes.size() <= 256 * kRecord);
  }
  check_safe(medium);
}

TEST_CASE("ZX Microdrive names use control codes and can be empty", "[media][damage]") {
  const auto* blank = find_blank("mdr");
  REQUIRE(blank != nullptr);

  Bytes control = make_blank(*blank, {});
  control.resize(10 * kLength + 1);
  put_descriptor(control, 0, 2, 0, kRecord, "A\001B");
  auto medium = open_medium(std::move(control), "control.mdr");
  check_safe(medium);

  Bytes empty = make_blank(*blank, {});
  empty.resize(10 * kLength + 1);
  put_descriptor(empty, 0, 2, 0, kRecord, "");
  medium = open_medium(std::move(empty), "empty.mdr");
  check_safe(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto list = medium.volumes[0].files->list();
    if (!list.empty()) {
      CHECK(list[0].name.empty());
    }
  }
}

TEST_CASE("ZX Microdrive directory sectors are all FF or all 00", "[media][damage]") {
  const auto* blank = find_blank("mdr");
  REQUIRE(blank != nullptr);
  Bytes ff = make_blank(*blank, {});
  for (auto& byte : ff) {
    byte = 0xFF;
  }
  CHECK(open_medium(std::move(ff), "ff.mdr").volumes.size() <= 1);

  Bytes zero = make_blank(*blank, {});
  for (auto& byte : zero) {
    byte = 0;
  }
  CHECK(open_medium(std::move(zero), "zero.mdr").volumes.size() <= 1);
}

TEST_CASE("ZX Microdrive sectors with zero flags remain usable", "[media][damage]") {
  const auto* blank = find_blank("mdr");
  REQUIRE(blank != nullptr);
  Bytes image = make_blank(*blank, {});
  image.resize(10 * kLength + 1);
  image[0] = 0;
  image[kDescriptor] = 0;

  const auto medium = open_medium(std::move(image), "zero-flags.mdr");
  CHECK((medium.volumes.empty() || medium.volumes[0].files));
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    check_safe(medium);
  }
}

} // namespace vitrine::media
