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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kVdkHeader = 12;
constexpr std::size_t kDirectory = 19;

void put_be24(Bytes& bytes, std::size_t at, std::uint64_t value) {
  bytes.at(at) = static_cast<std::uint8_t>(value >> 16);
  bytes.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
  bytes.at(at + 2) = static_cast<std::uint8_t>(value);
}

void put_be16(Bytes& bytes, std::size_t at, std::uint64_t value) {
  bytes.at(at) = static_cast<std::uint8_t>(value >> 8);
  bytes.at(at + 1) = static_cast<std::uint8_t>(value);
}

void put_be32(Bytes& bytes, std::size_t at, std::uint64_t value) {
  bytes.at(at) = static_cast<std::uint8_t>(value >> 24);
  bytes.at(at + 1) = static_cast<std::uint8_t>(value >> 16);
  bytes.at(at + 2) = static_cast<std::uint8_t>(value >> 8);
  bytes.at(at + 3) = static_cast<std::uint8_t>(value);
}

Bytes blank() {
  return media::make_blank(*media::find_blank("os9"), {});
}

Bytes sectors(Bytes image) {
  if (image.size() < kVdkHeader) {
    return {};
  }
  return Bytes(image.begin() + kVdkHeader, image.end());
}

std::unique_ptr<media::FilingSystem> open(const Bytes& image, std::vector<media::Range> bad = {}) {
  auto source = std::make_shared<media::MemorySource>(image, std::move(bad));
  return media::open_os9_rbf(source);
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
  media::ImageEdit edit(media::open_medium(image, "disk.vdk"));
  (void)edit.add(0, "", {std::string(name), contents, {}, {}});
  return edit.image();
}

std::optional<media::FileEntry> find_entry(Bytes& image, std::string_view name) {
  const auto medium = media::open_medium(image, "disk.vdk");
  if (medium.volumes.empty() || medium.volumes[0].files == nullptr) {
    return std::nullopt;
  }
  return media::find_file(*medium.volumes[0].files, name);
}

} // namespace

TEST_CASE("OS-9 file sector run points to itself", "[media][damage]") {
  Bytes image = image_with_file("SELF", Bytes(600, 0x5A));
  const auto entry = find_entry(image, "SELF");
  REQUIRE(entry);
  Bytes data = sectors(image);
  const std::size_t descriptor = static_cast<std::size_t>(entry->where) * kSector;
  put_be24(data, descriptor + 16, entry->where);
  put_be16(data, descriptor + 19, 1);
  put_be32(data, descriptor + 9, 512);

  auto files = open(data);
  REQUIRE(files);
  check_usable(*files);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  const auto found = std::find_if(entries.begin(), entries.end(),
                                  [](const media::FileEntry& f) { return f.name == "SELF"; });
  REQUIRE(found != entries.end());
  const auto read = files->read(*found);
  CHECK(read.bytes.size() == 256);
  CHECK_FALSE(read.problem.empty());
  CHECK(read.problem == "the disk has less of it than its length says");
}

TEST_CASE("OS-9 file sector run points past the disk", "[media][damage]") {
  Bytes image = image_with_file("PAST", Bytes(300, 0xA5));
  const auto entry = find_entry(image, "PAST");
  REQUIRE(entry);
  Bytes data = sectors(image);
  const std::size_t descriptor = static_cast<std::size_t>(entry->where) * kSector;
  put_be24(data, descriptor + 16, 1440);
  put_be16(data, descriptor + 19, 1);
  put_be32(data, descriptor + 9, 256);

  auto files = open(data);
  REQUIRE(files);
  check_usable(*files);
  const auto entries = files->list();
  const auto found = std::find_if(entries.begin(), entries.end(),
                                  [](const media::FileEntry& f) { return f.name == "PAST"; });
  REQUIRE(found != entries.end());
  const auto read = files->read(*found);
  CHECK(read.bytes.empty());
  CHECK(read.problem == "its list of sectors leads off the disk");
}

TEST_CASE("OS-9 directory sector and disk fields use FF or extreme values", "[media][damage]") {
  SECTION("every directory sector byte is FF") {
    Bytes image = sectors(blank());
    std::fill_n(image.begin() + kDirectory * kSector, kSector, std::uint8_t{0xFF});

    const auto files = open(image);
    CHECK(files == nullptr);
  }
  SECTION("every directory sector byte is 00") {
    Bytes image = sectors(blank());
    std::fill_n(image.begin() + kDirectory * kSector, kSector, std::uint8_t{0});

    const auto files = open(image);
    CHECK(files == nullptr);
  }
  SECTION("sector geometry fields are zero") {
    Bytes image = sectors(blank());
    put_be24(image, 0, 0);
    put_be16(image, 6, 0);

    const auto files = open(image);
    CHECK(files == nullptr);
  }
  SECTION("sector and count fields use their largest values") {
    Bytes image = sectors(blank());
    put_be24(image, 0, 0xFFFFFF);
    put_be16(image, 4, 0xFFFF);
    put_be16(image, 6, 0xFFFF);
    put_be24(image, 8, 0xFFFFFF);

    const auto files = open(image);
    CHECK(files == nullptr);
  }
}
