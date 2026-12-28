// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBlock = 1024;
constexpr std::size_t kEntry = 26;
constexpr std::size_t kDirectory = kBlock;

std::uint16_t word(const Bytes& image, std::size_t at) {
  return static_cast<std::uint16_t>(image[at] | static_cast<std::uint16_t>(image[at + 1]) << 8);
}

std::span<const std::uint8_t> entry(const Bytes& image, std::size_t slot) {
  return std::span(image).subspan(kDirectory + slot * kEntry, kEntry);
}

std::size_t left_slot(const Bytes& image) {
  for (std::size_t slot = 1; slot < 39; ++slot) {
    if ((entry(image, slot)[12] & 0x01) != 0) {
      return slot;
    }
  }
  return 0;
}

std::size_t left_start(const Bytes& image) {
  const auto slot = left_slot(image);
  REQUIRE(slot != 0);
  return static_cast<std::size_t>(word(image, kDirectory + slot * kEntry + 13));
}

std::size_t left_blocks(const Bytes& image) {
  const auto slot = left_slot(image);
  REQUIRE(slot != 0);
  return word(image, kDirectory + slot * kEntry + 17);
}

Bytes pattern(std::size_t size, std::uint8_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

media::Medium reopen(const Bytes& image) {
  return media::open_medium(image, "disk.dsk");
}

} // namespace

TEST_CASE("Adam EOS edit: deleting the files backwards returns every block", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("adam"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.dsk"));
  (void)edit.add(0, "", {"a", pattern(1024, 12), "", {}});
  (void)edit.add(0, "", {"b", pattern(2048, 13), "", {}});
  (void)edit.add(0, "", {"c", pattern(3072, 14), "", {}});
  edit.remove(0, "C");
  edit.remove(0, "B");
  edit.remove(0, "A");

  image = edit.image();
  const auto medium = reopen(image);
  CHECK(medium.volumes[0].files->list().empty());
  REQUIRE(medium.volumes[0].files->free_bytes());
  CHECK(*medium.volumes[0].files->free_bytes() == 158 * kBlock);
  CHECK(left_slot(image) == 3);
  CHECK(left_start(image) == 2);
  CHECK(left_blocks(image) == 158);
}

TEST_CASE("Adam EOS edit: deleting the files in a mixed order returns every block", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("adam"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.dsk"));
  (void)edit.add(0, "", {"a", pattern(1024, 15), "", {}});
  (void)edit.add(0, "", {"b", pattern(2048, 16), "", {}});
  (void)edit.add(0, "", {"c", pattern(3072, 17), "", {}});
  edit.remove(0, "B");
  edit.remove(0, "A");
  edit.remove(0, "C");

  image = edit.image();
  const auto medium = reopen(image);
  CHECK(medium.volumes[0].files->list().empty());
  REQUIRE(medium.volumes[0].files->free_bytes());
  CHECK(*medium.volumes[0].files->free_bytes() == 158 * kBlock);
  CHECK(left_slot(image) == 3);
  CHECK(left_start(image) == 2);
  CHECK(left_blocks(image) == 158);
}

TEST_CASE("Adam EOS edit: BLOCKS LEFT is correct after several deletions in any order", "[media][edit]") {
  const std::array<std::array<std::string, 3>, 3> orders = {
      std::array<std::string, 3>{"A", "B", "C"},
      std::array<std::string, 3>{"C", "B", "A"},
      std::array<std::string, 3>{"B", "A", "C"},
  };
  for (const auto& order : orders) {
    Bytes image = media::make_blank(*media::find_blank("adam"), {});
    media::ImageEdit edit(media::open_medium(image, "disk.dsk"));
    (void)edit.add(0, "", {"a", pattern(1024, 18), "", {}});
    (void)edit.add(0, "", {"b", pattern(2048, 19), "", {}});
    (void)edit.add(0, "", {"c", pattern(3072, 20), "", {}});
    for (const auto& name : order) {
      edit.remove(0, name);
    }
    image = edit.image();
    const auto medium = reopen(image);
    CHECK(medium.volumes[0].files->list().empty());
    REQUIRE(medium.volumes[0].files->free_bytes());
    CHECK(*medium.volumes[0].files->free_bytes() == 158 * kBlock);
    CHECK(left_slot(image) == 3);
    CHECK(left_start(image) == 2);
    CHECK(left_blocks(image) == 158);
  }
}
