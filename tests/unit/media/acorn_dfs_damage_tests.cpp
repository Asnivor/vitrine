// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

void exercise(const Bytes& image) {
  const auto source = std::make_shared<MemorySource>(image);
  const auto files = open_acorn_dfs(source, true);
  if (!files) {
    return;
  }
  const auto entries = files->list();
  CHECK(entries.size() <= 31);
  for (const auto& entry : entries) {
    CHECK(entry.size <= 262143u);
    const auto read = files->read(entry);
    CHECK(read.bytes.size() <= 262143u);
  }
  const auto free = files->free_bytes();
  if (free) {
    CHECK(*free <= image.size());
  }
}

Bytes dfs_blank() {
  const Blank* blank = find_blank("bbc");
  REQUIRE(blank != nullptr);
  return make_blank(*blank, {});
}

void set_entry(Bytes& d, std::size_t i, std::uint64_t place, std::uint64_t size) {
  for (std::size_t n = 0; n < 7; ++n) {
    d[i + n] = 'Z';
  }
  d[i + 7] = '$';
  d[256 + i + 4] = static_cast<std::uint8_t>(size);
  d[256 + i + 5] = static_cast<std::uint8_t>(size >> 8);
  d[256 + i + 6] = static_cast<std::uint8_t>((size >> 16 & 3) << 4 | (place >> 8 & 3));
  d[256 + i + 7] = static_cast<std::uint8_t>(place);
}

} // namespace

TEST_CASE("Acorn DFS: an image cut short before a directory sector gives no filing system", "[media][damage]") {
  exercise(Bytes(511, 0));
  const auto files = open_acorn_dfs(std::make_shared<MemorySource>(Bytes(511, 0)), true);
  CHECK_FALSE(files);
}

TEST_CASE("Acorn DFS: file data cut short at the image end is reported", "[media][damage]") {
  Bytes image = dfs_blank();
  ImageEdit edit(open_medium(image, "disk.ssd"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"DATA", std::vector<std::uint8_t>(300, 0x5A), {}, {}});
  image = edit.image();
  image.resize(512);

  const auto files = open_acorn_dfs(std::make_shared<MemorySource>(image), true);
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].name == "DATA");
  CHECK(entries[0].size == 300);
  const auto read = files->read(entries[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.bytes.empty());
  CHECK(read.problem == "its end is past the end of the disk");
  CHECK(read.bad.empty());
}

TEST_CASE("Acorn DFS: catalogue counts and sector places at their largest do not allocate greatly", "[media][damage]") {
  Bytes image = dfs_blank();
  image[261] = 248;
  for (std::size_t i = 8; i <= 248; i += 8) {
    set_entry(image, i, 1023, 262143);
  }
  const auto files = open_acorn_dfs(std::make_shared<MemorySource>(image), true);
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 31);
  const auto free = files->free_bytes();
  REQUIRE(free);
  CHECK(*free == 0);
  for (const auto& entry : entries) {
    CHECK(entry.where == 1023);
    CHECK(entry.size == 262143);
    const auto read = files->read(entry);
    CHECK_FALSE(read.whole());
    CHECK(read.bytes.empty());
    CHECK(read.problem == "its end is past the end of the disk");
  }
}

TEST_CASE("Acorn DFS: a catalogue of every FF byte gives no filing system", "[media][damage]") {
  Bytes image = dfs_blank();
  for (std::size_t i = 0; i < 512; ++i) {
    image[i] = 0xFF;
  }
  image[261] = 8;
  exercise(image);
  const auto files = open_acorn_dfs(std::make_shared<MemorySource>(image), true);
  CHECK_FALSE(files);
}

TEST_CASE("Acorn DFS: zero catalogue names, sectors and geometry give no endless work", "[media][damage]") {
  for (const bool sectors_zero : {false, true}) {
    Bytes image = dfs_blank();
    for (std::size_t i = 8; i < 16; ++i) {
      image[i] = 0;
    }
    image[261] = sectors_zero ? 0 : 8;
    if (sectors_zero) {
      image[262] = 0;
      image[263] = 0;
    }
    exercise(image);
    const auto files = open_acorn_dfs(std::make_shared<MemorySource>(image), true);
    CHECK_FALSE(files);
  }
}

} // namespace vitrine::media
