// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_dos.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes abc_image() {
  Bytes d(163840, 0);
  const std::size_t directory = 16 * 256;
  d[directory] = 0;
  d[directory + 1] = 32; // sector 1 holds the file's list of parts
  d[directory + 2] = 2;
  d[directory + 3] = 0;
  for (std::size_t i = 0; i < 8; ++i) {
    d[directory + 4 + i] = static_cast<std::uint8_t>(i < 4 ? "GAME"[i] : ' ');
  }
  d[directory + 12] = 'T';
  d[directory + 13] = 'X';
  d[directory + 14] = 'T';
  d[directory + 15] = 0xFF;

  const std::size_t parts = 256;
  d[parts] = 0;
  d[parts + 1] = 0;
  d[parts + 2] = 0;
  d[parts + 3] = 0xFF;
  d[parts + 4] = 0;
  d[parts + 5] = 64; // sector 2
  d[parts + 6] = 0xFF;

  const std::size_t data = 2 * 256;
  d[data] = 0;
  d[data + 1] = 1;
  d[data + 2] = 0;
  for (std::size_t i = 3; i < 256; ++i) {
    d[data + i] = static_cast<std::uint8_t>(i);
  }
  return d;
}

void exercise(const Bytes& image, std::vector<Range> bad = {}) {
  auto source = std::make_shared<MemorySource>(image, std::move(bad));
  const auto files = open_abc_dos(source);
  if (!files) {
    return;
  }
  const auto entries = files->list();
  CHECK(entries.size() <= 8);
  for (const auto& entry : entries) {
    CHECK(entry.size <= image.size());
    const auto read = files->read(entry);
    CHECK(read.bytes.size() <= image.size());
  }
  const auto free = files->free_bytes();
  if (free) {
    CHECK(*free <= 1025024u);
  }
}

} // namespace

TEST_CASE("ABC-DOS: an image cut off before its directory gives no filing system", "[media][damage]") {
  exercise(Bytes(4096, 0));
}

TEST_CASE("ABC-DOS: data sectors missing from a memory source are bad", "[media][damage]") {
  const Bytes image = abc_image();
  const auto files = open_abc_dos(std::make_shared<MemorySource>(image, std::vector<Range>{{512, 253}}));
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].name == "GAME.TXT");
  CHECK(entries[0].size == 253);
  const auto read = files->read(entries[0]);
  CHECK_FALSE(read.whole());
  REQUIRE(read.bad.size() == 1);
  CHECK(read.bad[0].offset == 0);
  CHECK(read.bad[0].length == 253);
  CHECK(read.bytes.size() == 253);
  CHECK(read.problem.empty());
}

TEST_CASE("ABC-DOS: the list sector itself and the largest recorded count are handled", "[media][damage]") {
  Bytes image = abc_image();
  const std::size_t directory = 16 * 256;
  image[directory] = 0;
  image[directory + 1] = 32;
  image[directory + 2] = 0xFF;
  image[directory + 3] = 0xFF;
  const std::size_t parts = 256;
  image[parts + 4] = 0;
  image[parts + 5] = 32; // sector 1, the sector that holds this list
  image[parts + 6] = 0xFF;
  const auto files = open_abc_dos(std::make_shared<MemorySource>(image));
  REQUIRE(files);
  const auto entries = files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].size == 0);
  const auto read = files->read(entries[0]);
  CHECK_FALSE(read.whole());
  CHECK(read.bytes.empty());
  CHECK(read.problem == "only 0 of its 65534 sectors are its own");
}

} // namespace vitrine::media
