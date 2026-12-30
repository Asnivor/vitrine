// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kBlock = 256;
constexpr std::size_t kEntry = 16;

Bytes numbers(std::size_t size, std::uint8_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

unsigned le16(const Bytes& bytes, std::size_t at) {
  return bytes.at(at) | static_cast<unsigned>(bytes.at(at + 1)) << 8;
}

void check_file(const media::Medium& medium, std::string_view path, const Bytes& expected) {
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  const auto file = media::find_file(*medium.volumes[0].files, path);
  REQUIRE(file);
  const auto read = medium.volumes[0].files->read(*file);
  REQUIRE(read.whole());
  CHECK(read.bytes == expected);
}

void check_free(const media::Medium& medium, unsigned blocks) {
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  const auto free = medium.volumes[0].files->free_bytes();
  REQUIRE(free);
  // The blank has 719 data blocks after the directory record. Free bytes are whole blocks.
  CHECK(*free == static_cast<std::uint64_t>(blocks) * kBlock);
}

void check_directory_entry(const Bytes& image, std::size_t index, unsigned used, unsigned start, unsigned end,
                           std::string_view name) {
  const auto at = kBlock + index * kEntry;
  CHECK(le16(image, at) == used);
  CHECK(le16(image, at + 2) == start);
  CHECK(le16(image, at + 4) == end);
  for (std::size_t i = 0; i < 10; ++i) {
    const char expected = i < name.size() ? name[i] : ' ';
    CHECK(image.at(at + 6 + i) == static_cast<std::uint8_t>(expected));
  }
}

} // namespace

TEST_CASE("Opus Discovery edit: a gap takes a file of exactly the remaining size", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("opd"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.opd"));
  const auto first = edit.add(0, "", {"FIRST", numbers(249, 1), {}, {}});
  const auto middle = edit.add(0, "", {"MIDDLE", numbers(249, 2), {}, {}});
  (void)edit.add(0, "", {"LAST", numbers(249, 3), {}, {}});
  edit.remove(0, middle);
  const auto in_gap = edit.add(0, "", {"GAP", numbers(249, 4), {}, {}});
  image = edit.image();
  const auto medium = media::open_medium(image, "disk.opd");
  check_file(medium, first, numbers(249, 1));
  check_file(medium, "GAP", numbers(249, 4));
  check_file(medium, "LAST", numbers(249, 3));
  check_free(medium, 709);

  // There are two original directory entries plus one file entry in each gap. The
  // gap after block 7 is one block: entry 1 ends at 7, entry 2 starts at 8.
  check_directory_entry(image, 0, 0x00FF, 0, 6, "blank");
  check_directory_entry(image, 1, 255, 7, 7, "FIRST");
  check_directory_entry(image, 2, 255, 8, 8, "GAP");
  check_directory_entry(image, 3, 255, 9, 9, "LAST");
  check_directory_entry(image, 4, 0x00FF, 719, 0xFFFF, "blank");
}

TEST_CASE("Opus Discovery edit: BASIC and BASIC LINE kinds keep their headers", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("opd"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.opd"));
  const Bytes plain = {'H', 'I'};
  const Bytes lined = {'1', '0', ' ', 'R', 'E', 'M'};
  const auto basic = edit.add(0, "", {"BASIC", plain, "BASIC", {}});
  const auto line = edit.add(0, "", {"LINE", lined, "BASIC LINE 10", {}});
  image = edit.image();
  const auto medium = media::open_medium(image, "disk.opd");
  check_file(medium, basic, plain);
  check_file(medium, line, lined);
  check_free(medium, 710);

  // BASIC has line 0x8000; BASIC LINE 10 has 10. Both payload lengths are 2 and 6.
  check_directory_entry(image, 1, 8, 7, 7, "BASIC");
  check_directory_entry(image, 2, 12, 8, 8, "LINE");
  CHECK(le16(image, 8 * kBlock + 1) == 2);
  CHECK(le16(image, 8 * kBlock + 3) == 0x8000);
  CHECK(le16(image, 8 * kBlock + 5) == 2);
  CHECK(le16(image, 9 * kBlock + 1) == 6);
  CHECK(le16(image, 9 * kBlock + 3) == 10);
  CHECK(le16(image, 9 * kBlock + 5) == 6);
  const auto& files = *medium.volumes[0].files;
  const auto basic_file = media::find_file(files, "BASIC");
  const auto line_file = media::find_file(files, "LINE");
  REQUIRE(basic_file);
  REQUIRE(line_file);
  CHECK(basic_file->kind == "BASIC");
  CHECK(line_file->kind == "BASIC LINE 10");
}

TEST_CASE("Opus Discovery edit: CODE kind keeps its start address", "[media][edit]") {
  Bytes image = media::make_blank(*media::find_blank("opd"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.opd"));
  const Bytes code = numbers(293, 5);
  const auto name = edit.add(0, "", {"SCREEN", code, "CODE 32768", {}});
  image = edit.image();
  const auto medium = media::open_medium(image, "disk.opd");
  check_file(medium, name, code);
  check_free(medium, 710);

  // 7 header bytes plus 293 payload bytes equal 300 bytes. Two blocks hold 300
  // bytes, with 299 less one used bytes in the final block of the run.
  check_directory_entry(image, 1, 43, 7, 8, "SCREEN");
  CHECK(image.at(8 * kBlock) == 3);
  CHECK(le16(image, 8 * kBlock + 1) == 293);
  CHECK(le16(image, 8 * kBlock + 3) == 32768);
  CHECK(le16(image, 8 * kBlock + 5) == 0x8000);
  const auto& files = *medium.volumes[0].files;
  const auto file = media::find_file(files, "SCREEN");
  REQUIRE(file);
  CHECK(file->kind == "CODE 32768,293");
}
