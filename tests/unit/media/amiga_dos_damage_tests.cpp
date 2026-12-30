// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

void set_be32(Bytes& image, std::size_t at, std::uint32_t value) {
  image[at] = static_cast<std::uint8_t>(value >> 24);
  image[at + 1] = static_cast<std::uint8_t>(value >> 16);
  image[at + 2] = static_cast<std::uint8_t>(value >> 8);
  image[at + 3] = static_cast<std::uint8_t>(value);
}

std::uint32_t get_be32(const Bytes& image, std::size_t at) {
  return static_cast<std::uint32_t>(image[at]) << 24 | static_cast<std::uint32_t>(image[at + 1]) << 16 |
         static_cast<std::uint32_t>(image[at + 2]) << 8 | image[at + 3];
}

void sum_block(Bytes& image, std::size_t block) {
  constexpr std::size_t kBlock = 512;
  const std::size_t start = block * kBlock;
  set_be32(image, start + 20, 0);
  std::uint32_t sum = 0;
  for (std::size_t at = start; at < start + kBlock; at += 4) {
    sum += get_be32(image, at);
  }
  set_be32(image, start + 20, 0u - sum);
}

Bytes add_amiga_file(std::string_view name, const Bytes& contents, std::string_view kind = "Text") {
  const auto* blank = find_blank("amiga");
  REQUIRE(blank != nullptr);
  ImageEdit edit(open_medium(make_blank(*blank, {}), "disk.adf"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {std::string(name), contents, std::string(kind), {}});
  return edit.image();
}

std::optional<FileEntry> first_file(const Medium& medium) {
  if (medium.volumes.empty() || !medium.volumes[0].files) {
    return std::nullopt;
  }
  const auto entries = medium.volumes[0].files->list();
  if (entries.empty()) {
    return std::nullopt;
  }
  return entries[0];
}

void exercise(const Bytes& image) {
  const auto medium = open_medium(image, "disk.adf");
  if (medium.volumes.empty()) {
    return;
  }
  REQUIRE(medium.volumes.size() <= 1);
  for (const auto& volume : medium.volumes) {
    if (!volume.files) {
      continue;
    }
    const auto free = volume.files->free_bytes();
    if (free) {
      CHECK(*free <= 64u * 1024u * 1024u);
    }
    const auto entries = volume.files->list();
    for (const auto& entry : entries) {
      const auto data = volume.files->read(entry);
      if (data.bad.empty() && data.problem.empty()) {
        CHECK(data.bytes.size() <= 64u * 1024u * 1024u);
      }
    }
  }
}

} // namespace

TEST_CASE("AmigaDOS damage: a cut short directory has no entries", "[media][damage]") {
  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    auto image = add_amiga_file("TEXT", {1, 2, 3});
    constexpr std::size_t kRoot = 880;
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kRoot * 512 + 24),
                512 - 24 - 204, fill);
    set_be32(image, kRoot * 512 + 20, 0);
    sum_block(image, kRoot);
    const auto medium = open_medium(image, "disk.adf");
    if (!medium.volumes.empty() && medium.volumes[0].files) {
      CHECK(medium.volumes[0].files->list().empty());
    }
  }
}

TEST_CASE("AmigaDOS damage: a cut short free block map stays bounded", "[media][damage]") {
  auto image = add_amiga_file("MAP", Bytes(600, 0x55));
  constexpr std::size_t kRoot = 880;
  set_be32(image, kRoot * 512 + 312, 0);
  set_be32(image, kRoot * 512 + 416, 0xFFFFFFFF);
  sum_block(image, kRoot);

  exercise(image);
  const auto medium = open_medium(image, "disk.adf");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto free = medium.volumes[0].files->free_bytes();
    CHECK((!free || *free <= 64u * 1024u * 1024u));
  }
}

TEST_CASE("AmigaDOS damage: an extension block loop and a past-end pointer are harmless", "[media][damage]") {
  for (const bool loop : {false, true}) {
    auto image = add_amiga_file("CHAIN", Bytes(70000, 0x33));
    const auto medium = open_medium(image, "disk.adf");
    const auto file = first_file(medium);
    REQUIRE(file);
    constexpr std::size_t kBlock = 512;
    const std::size_t header = file->where * kBlock;
    const std::size_t extension = 881;
    set_be32(image, header + kBlock - 8, extension);
    sum_block(image, file->where);

    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(extension * kBlock), kBlock, std::uint8_t{0});
    set_be32(image, extension * kBlock, 16);
    set_be32(image, extension * kBlock + 4, static_cast<std::uint32_t>(extension));
    set_be32(image, extension * kBlock + 504, loop ? extension : 1759);
    sum_block(image, extension);
    exercise(image);

    const auto damaged = open_medium(image, "disk.adf");
    if (!damaged.volumes.empty() && damaged.volumes[0].files) {
      const auto entries = damaged.volumes[0].files->list();
      if (!entries.empty()) {
        const auto data = damaged.volumes[0].files->read(entries[0]);
        CHECK_FALSE(data.bytes.size() > 64u * 1024u * 1024u);
      }
    }
  }
}

TEST_CASE("AmigaDOS damage: largest lengths and counts stay bounded", "[media][damage]") {
  auto image = add_amiga_file("MAX", {1});
  const auto medium = open_medium(image, "disk.adf");
  const auto file = first_file(medium);
  REQUIRE(file);
  const std::size_t header = file->where * 512;
  set_be32(image, header + 324, 0xFFFFFFFF);
  for (std::size_t at = header + 308; at <= header + 488; at += 4) {
    set_be32(image, at, 0xFFFFFFFF);
  }
  set_be32(image, header + 504, 0xFFFFFFFF);
  sum_block(image, file->where);

  exercise(image);
  const auto damaged = open_medium(image, "disk.adf");
  if (!damaged.volumes.empty() && damaged.volumes[0].files) {
    const auto entries = damaged.volumes[0].files->list();
    if (!entries.empty()) {
      const auto data = damaged.volumes[0].files->read(entries[0]);
      CHECK_FALSE(data.bytes.size() > 64u * 1024u * 1024u);
    }
  }
}

} // namespace vitrine::media
