// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace media = vitrine::media;

namespace {

constexpr std::size_t kSector = 512;
constexpr std::size_t kRoot = 2;
constexpr std::size_t kIndex = 14;
constexpr std::size_t kAnode = 16;
constexpr std::size_t kDirectory = 20;

void put(std::span<std::uint8_t> data, std::size_t at, std::string_view text) {
  std::memcpy(data.data() + at, text.data(), text.size());
}

void put_be16(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  data[at] = static_cast<std::uint8_t>(value >> 8);
  data[at + 1] = static_cast<std::uint8_t>(value);
}

void put_be32(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  put_be16(data, at, value >> 16);
  put_be16(data, at + 2, value);
}

void anode(std::span<std::uint8_t> data, std::uint32_t number, std::uint32_t length, std::uint32_t start,
           std::uint32_t next) {
  const std::size_t at = kAnode * kSector + 16 + 12 * number;
  put_be32(data, at, length);
  put_be32(data, at + 4, start);
  put_be32(data, at + 8, next);
}

void entry(std::span<std::uint8_t> data, std::size_t at, std::int8_t type, std::uint32_t object,
           std::uint32_t size, std::string_view name) {
  const std::size_t length = 24 + name.size();
  data[at] = static_cast<std::uint8_t>(length);
  data[at + 1] = static_cast<std::uint8_t>(type);
  put_be32(data, at + 2, object);
  put_be32(data, at + 6, size);
  data[at + 16] = 0;
  data[at + 17] = static_cast<std::uint8_t>(name.size());
  std::memcpy(data.data() + at + 18, name.data(), name.size());
  data[at + 18 + name.size()] = 0;
}

std::vector<std::uint8_t> pfs3_file() {
  std::vector<std::uint8_t> image(1000 * kSector, 0);
  auto data = std::span(image);
  put(data, 0, "PFS\1");
  put(data, kRoot * kSector, "PFS\1");
  put_be32(data, kRoot * kSector + 4, 0x7F);
  data[kRoot * kSector + 20] = 4;
  put(data, kRoot * kSector + 21, "Work");
  put_be32(data, kRoot * kSector + 52, 99);
  put_be32(data, kRoot * kSector + 56, 2);
  put_be16(data, kRoot * kSector + 64, 1024);
  put_be32(data, kRoot * kSector + 68, 800);
  put_be32(data, kRoot * kSector + 72, 50);
  put_be32(data, kRoot * kSector + 84, 1000);
  put_be32(data, kRoot * kSector + 88, 10);

  put(data, kIndex * kSector, "IB");
  put(data, kAnode * kSector, "AB");
  put_be32(data, kIndex * kSector + 12, kAnode);
  put_be32(data, kRoot * kSector + 116, kIndex);

  anode(data, 5, 1, kDirectory, 0);
  anode(data, 6, 1, 500, 7);
  anode(data, 7, 1, 300, 0);

  put(data, kDirectory * kSector, "DB");
  entry(data, kDirectory * kSector + 20, -3, 6, 700, "One");
  return image;
}

void exercise(const media::FilingSystem& files) {
  const auto entries = files.list();
  const auto free_bytes = files.free_bytes();
  for (const auto& entry : entries) {
    (void)free_bytes;
    const auto data = files.read(entry);
    CHECK((!data.bad.empty() || !data.problem.empty() || data.whole()));
    if (entry.folder) {
      const auto inside = files.list(&entry);
      for (const auto& child : inside) {
        (void)files.read(child);
      }
    }
  }
}

} // namespace

TEST_CASE("PFS3 damage: a directory block is cut short", "[media][damage]") {
  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    auto image = pfs3_file();
    std::ranges::fill(std::span(image).subspan(kDirectory * kSector, kSector),
                      std::uint8_t{fill});
    const auto source = std::make_shared<media::MemorySource>(std::move(image));
    const auto files = media::open_pfs3(source);
    if (files != nullptr) {
      exercise(*files);
      CHECK(files->list().empty());
    }
  }

  for (const std::string_view name : {"", "\x01"}) {
    auto image = pfs3_file();
    std::ranges::fill(std::span(image).subspan(kDirectory * kSector + 20, kSector - 20), std::uint8_t{0});
    entry(std::span(image), kDirectory * kSector + 20, -3, 6, 700, name);
    const auto source = std::make_shared<media::MemorySource>(std::move(image));
    const auto files = media::open_pfs3(source);
    if (files != nullptr) {
      exercise(*files);
    }
  }
}

TEST_CASE("PFS3 damage: an index block is missing", "[media][damage]") {
  auto image = pfs3_file();
  std::ranges::fill(std::span(image).subspan(kIndex * kSector, kSector), std::uint8_t{0xFF});
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  CHECK(files->list().empty());
  CHECK(files->free_bytes().has_value());
}

TEST_CASE("PFS3 damage: an anode block is missing", "[media][damage]") {
  auto image = pfs3_file();
  std::ranges::fill(std::span(image).subspan(kAnode * kSector, kSector), std::uint8_t{0});
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  exercise(*files);
  CHECK(files->list().empty());
  CHECK(files->free_bytes().has_value());
}

TEST_CASE("PFS3 damage: a file data block is cut short", "[media][damage]") {
  auto image = pfs3_file();
  anode(std::span(image), 6, 1, 500, 7);
  anode(std::span(image), 7, 1, 600, 0);
  image.resize(600 * kSector);
  put_be32(std::span(image).subspan(kRoot * kSector, kSector), 84, 600);
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  exercise(*files);
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.bad.empty());
  CHECK(data.bytes.size() == 700);
}

TEST_CASE("PFS3 damage: a chain points to itself", "[media][damage]") {
  auto image = pfs3_file();
  anode(std::span(image), 6, 1, 500, 6);
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  exercise(*files);
  const auto data = files->read(entries.front());
  CHECK(data.problem.find("loops") != std::string::npos);
  CHECK(data.bytes.size() <= 512);
}

TEST_CASE("PFS3 damage: a chain points past the end", "[media][damage]") {
  auto image = pfs3_file();
  anode(std::span(image), 6, 1, 500, 0xFFFFFFF0u);
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  exercise(*files);
  const auto data = files->read(entries.front());
  CHECK_FALSE(data.problem.empty());
  CHECK(data.bytes.size() == 512);
}

TEST_CASE("PFS3 damage: a folder names itself as a child", "[media][damage]") {
  auto image = pfs3_file();
  std::ranges::fill(std::span(image).subspan(kDirectory * kSector + 20, kSector - 20), std::uint8_t{0});
  entry(std::span(image), kDirectory * kSector + 20, 2, 5, 0, "Self");
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  const auto top = files->list();
  REQUIRE_FALSE(top.empty());
  const auto inside = files->list(&top.front());
  exercise(*files);
  CHECK((inside.empty() || inside.size() <= 1));
}

TEST_CASE("PFS3 damage: largest lengths and invalid geometry", "[media][damage]") {
  auto image = pfs3_file();
  anode(std::span(image), 6, 0xFFFFFFFFu, 0xFFFFFFFFu, 0);
  entry(std::span(image), kDirectory * kSector + 20, -3, 6, 0xFFFFFFFFu, "Large");
  const auto source = std::make_shared<media::MemorySource>(std::move(image));
  const auto files = media::open_pfs3(source);
  REQUIRE(files != nullptr);
  const auto entries = files->list();
  REQUIRE_FALSE(entries.empty());
  exercise(*files);
  const auto data = files->read(entries.front());
  CHECK(data.bytes.size() <= source->size());
  CHECK_FALSE(data.problem.empty());

  auto zero = pfs3_file();
  put_be32(std::span(zero).subspan(kRoot * kSector, kSector), 52, 0);
  put_be32(std::span(zero).subspan(kRoot * kSector, kSector), 56, 0);
  put_be32(std::span(zero).subspan(kRoot * kSector, kSector), 84, 0);
  put_be16(std::span(zero).subspan(kRoot * kSector, kSector), 64, 0);
  const auto zero_source = std::make_shared<media::MemorySource>(std::move(zero));
  CHECK(media::open_pfs3(zero_source) == nullptr);
}
