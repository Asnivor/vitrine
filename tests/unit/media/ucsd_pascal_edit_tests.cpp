// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

struct Entry {
  std::uint16_t first;
  std::uint16_t end;
  std::uint16_t kind;
  std::string name;
  std::uint16_t last_bytes;
  std::uint16_t date;
};

void put_le16(Bytes& d, std::size_t at, std::uint16_t value) {
  d[at] = static_cast<std::uint8_t>(value);
  d[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

std::uint16_t le16(const Bytes& d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] | static_cast<std::uint16_t>(d[at + 1]) << 8);
}

Bytes pattern(std::size_t size, std::uint8_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

Bytes blank() {
  return media::make_blank(*media::find_blank("ucsd"), {});
}

void check_file(const media::Medium& medium, const std::string& name, const Bytes& expected) {
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  const auto found = media::find_file(*medium.volumes[0].files, name);
  REQUIRE(found);
  const auto read = medium.volumes[0].files->read(*found);
  CHECK(read.whole());
  CHECK(read.bytes == expected);
}

void check_directory_exact(const Bytes& image, const std::vector<Entry>& entries) {
  REQUIRE(image.size() == 280 * 512);

  // 280 is the blank disk's block count. Block 2 starts the 2 KB directory:
  // blocks 6 onward are files, and each of the 77 possible entries has 26 bytes.
  Bytes table(4 * 512);
  put_le16(table, 2, 6);
  table[6] = 5;
  std::ranges::copy(std::string_view("BLANK"), table.begin() + 7);
  put_le16(table, 14, 280);
  put_le16(table, 16, static_cast<std::uint16_t>(entries.size()));

  for (std::size_t n = 0; n < entries.size(); ++n) {
    const std::size_t at = (n + 1) * 26;
    const Entry& entry = entries[n];
    put_le16(table, at, entry.first);
    put_le16(table, at + 2, entry.end);
    put_le16(table, at + 4, entry.kind);
    table[at + 6] = static_cast<std::uint8_t>(entry.name.size());
    std::ranges::copy(entry.name, table.begin() + static_cast<std::ptrdiff_t>(at + 7));
    put_le16(table, at + 22, entry.last_bytes);
    put_le16(table, at + 24, entry.date);
  }

  CHECK(std::equal(table.begin(), table.end(), image.begin() + 2 * 512));
  CHECK(le16(image, 2 * 512 + 14) == 280);
  CHECK(le16(image, 2 * 512 + 16) == static_cast<std::uint16_t>(entries.size()));
}

Bytes check_snapshot(media::ImageEdit& edit, const std::vector<std::pair<std::string, Bytes>>& files,
                     std::uint64_t free_bytes, const std::vector<Entry>& entries) {
  const Bytes image = edit.image();
  const media::Medium medium = media::open_medium(image, "disk.po");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  const auto& filing = *medium.volumes[0].files;
  REQUIRE(filing.free_bytes());
  CHECK(*filing.free_bytes() == free_bytes);
  const auto listed = filing.list();
  REQUIRE(listed.size() == files.size());
  for (std::size_t i = 0; i < files.size(); ++i) {
    CHECK(listed[i].name == files[i].first);
  }
  for (const auto& [name, bytes] : files) {
    check_file(medium, name, bytes);
  }
  check_directory_exact(image, entries);
  return image;
}

media::ImageEdit make_edit() {
  return media::ImageEdit(media::open_medium(blank(), "disk.po"));
}

} // namespace

TEST_CASE("UCSD edit entries follow the order of their blocks", "[media][edit]") {
  media::ImageEdit edit = make_edit();

  CHECK(edit.add(0, "", {"alpha", pattern(513, 1), "data", {}}) == "ALPHA");
  CHECK(edit.add(0, "", {"bravo", pattern(128, 2), "data", {}}) == "BRAVO");
  CHECK(edit.add(0, "", {"charlie", pattern(2, 3), "data", {}}) == "CHARLIE");

  // Three contiguous runs start at block 6:
  // ALPHA has 513 bytes in blocks 6-7, BRAVO 128 bytes in block 8, and CHARLIE 2 bytes in block 9.
  check_snapshot(edit,
                 {{"ALPHA", pattern(513, 1)}, {"BRAVO", pattern(128, 2)}, {"CHARLIE", pattern(2, 3)}},
                 270 * 512,
                 {{6, 8, 5, "ALPHA", 1, 0},
                  {8, 9, 5, "BRAVO", 128, 0},
                  {9, 10, 5, "CHARLIE", 2, 0}});
}

TEST_CASE("UCSD edit does not split a file across pieces", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  (void)edit.add(0, "", {"first", pattern(100 * 512, 1), "data", {}});
  (void)edit.add(0, "", {"middle", pattern(100 * 512, 2), "data", {}});
  (void)edit.add(0, "", {"last", pattern(74 * 512, 3), "data", {}});
  edit.remove(0, "FIRST");
  edit.remove(0, "LAST");

  // FIRST used blocks 6-105 and LAST used blocks 206-279. MIDDLE still occupies blocks 106-205.
  // The remaining pieces are 100 and 74 blocks, so 101 blocks will not fit even though 174 blocks are free.
  CHECK_THROWS(edit.add(0, "", {"wide", pattern(101 * 512, 4), "data", {}}));
  check_snapshot(edit, {{"MIDDLE", pattern(100 * 512, 2)}}, 174 * 512,
                 {{106, 206, 5, "MIDDLE", 512, 0}});
}

TEST_CASE("UCSD edit fills a gap of exactly the needed size", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  (void)edit.add(0, "", {"first", pattern(512, 1), "data", {}});
  (void)edit.add(0, "", {"second", pattern(1024, 2), "data", {}});
  edit.remove(0, "FIRST");

  // Removing FIRST leaves block 6 as an exact one-block gap. SECOND remains in blocks 7-8.
  CHECK(edit.add(0, "", {"filler", pattern(512, 3), "data", {}}) == "FILLER");
  check_snapshot(edit, {{"FILLER", pattern(512, 3)}, {"SECOND", pattern(1024, 2)}}, 271 * 512,
                 {{6, 7, 5, "FILLER", 512, 0},
                  {7, 9, 5, "SECOND", 512, 0}});
}

TEST_CASE("UCSD edit keeps a 15 letter name's ending", "[media][edit]") {
  media::ImageEdit edit = make_edit();

  // FIFTEEN letters without an ending stay 15 letters. A three-letter ending keeps its dot and 11 stem letters,
  // because 11 stem letters plus the dot and TXT use exactly 15 characters.
  CHECK(edit.add(0, "", {"ABCDEFGHIJKLMNO", pattern(1, 1), "data", {}}) == "ABCDEFGHIJKLMNO");
  CHECK(edit.add(0, "", {"ABCDEFGHIJKLMNOP.TXT", pattern(1, 2), "data", {}}) == "ABCDEFGHIJK.TXT");
  check_snapshot(edit, {{"ABCDEFGHIJKLMNO", pattern(1, 1)}, {"ABCDEFGHIJK.TXT", pattern(1, 2)}},
                 272 * 512,
                 {{6, 7, 5, "ABCDEFGHIJKLMNO", 1, 0},
                  {7, 8, 5, "ABCDEFGHIJK.TXT", 1, 0}});
}

TEST_CASE("UCSD edit stops at 77 files", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  std::vector<std::pair<std::string, Bytes>> files;
  std::vector<Entry> entries;
  for (int i = 0; i < 77; ++i) {
    const std::string name = "F" + std::to_string(i);
    CHECK(edit.add(0, "", {name, {static_cast<std::uint8_t>(i)}, "data", {}}) == name);
    files.emplace_back(name, Bytes{static_cast<std::uint8_t>(i)});
    entries.push_back({static_cast<std::uint16_t>(6 + i), static_cast<std::uint16_t>(7 + i),
                       5, name, 1, 0});
  }

  // The 77 entries occupy blocks 6-82; the one remaining directory slot is entry 77.
  CHECK_THROWS(edit.add(0, "", {"extra", {1}, "data", {}}));
  check_snapshot(edit, files, 197 * 512, entries);
}

TEST_CASE("UCSD edit reads an empty file", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  CHECK(edit.add(0, "", {"empty", {}, "data", {}}) == "EMPTY");

  // Empty files take one block, as the format needs a block count, and encode 0 in the last-byte field.
  check_snapshot(edit, {{"EMPTY", {}}}, 273 * 512, {{6, 7, 5, "EMPTY", 0, 0}});
  const Bytes image = edit.image();
  const media::Medium medium = media::open_medium(image, "disk.po");
  const auto found = media::find_file(*medium.volumes[0].files, "empty");
  REQUIRE(found);
  CHECK(found->size == 0);
  const auto read = medium.volumes[0].files->read(*found);
  CHECK(read.whole());
  CHECK(read.bytes.empty());
}

TEST_CASE("UCSD edit renames a file without moving it", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  (void)edit.add(0, "", {"oldname", pattern(513, 5), "data", {}});

  CHECK(edit.rename(0, "OLDNAME", "newname.txt") == "NEWNAME.TXT");
  const Bytes image = edit.image();
  const media::Medium medium = media::open_medium(image, "disk.po");
  check_file(medium, "NEWNAME.TXT", pattern(513, 5));

  // Rename changes only the name and its length. It does not move the 513-byte file from blocks 6-7.
  const Bytes& d = *medium.data;
  const std::size_t entry = 2 * 512 + 26;
  CHECK(le16(d, entry) == 6);
  CHECK(le16(d, entry + 2) == 8);
  CHECK(d[entry + 6] == 11);
  CHECK(std::string(d.begin() + static_cast<std::ptrdiff_t>(entry + 7),
                    d.begin() + static_cast<std::ptrdiff_t>(entry + 7 + 11)) == "NEWNAME.TXT");
  CHECK(le16(d, entry + 22) == 1);
}

TEST_CASE("UCSD edit deletes a file and clears its directory entry", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  (void)edit.add(0, "", {"keep", pattern(512, 1), "data", {}});
  (void)edit.add(0, "", {"gone", pattern(512, 2), "data", {}});
  edit.remove(0, "GONE");

  // GONE occupied the second entry. Deleting it clears that entry and leaves KEEP at blocks 6-7.
  check_snapshot(edit, {{"KEEP", pattern(512, 1)}}, 273 * 512, {{6, 7, 5, "KEEP", 512, 0}});
}

TEST_CASE("UCSD edit renames and then deletes the last file", "[media][edit]") {
  media::ImageEdit edit = make_edit();
  (void)edit.add(0, "", {"first", pattern(300, 1), "data", "1983-05-28 12:00:00"});
  CHECK(edit.rename(0, "FIRST", "last") == "LAST");
  edit.remove(0, "LAST");

  // Deleting the sole file leaves 274 free blocks and the whole file-entry slot at zero.
  check_snapshot(edit, {}, 274 * 512, {});
  const Bytes image = edit.image();
  for (std::size_t i = 0; i < 26; ++i) {
    CHECK(image[2 * 512 + 26 + i] == 0);
  }
}
