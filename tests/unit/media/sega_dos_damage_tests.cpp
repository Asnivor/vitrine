// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/check/check.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace media = vitrine::media;
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSize = 163840;
constexpr std::size_t kSector = 256;
constexpr std::size_t kBlock = 1024;
constexpr std::size_t kDirectory = 20 * 16 * kSector;
constexpr std::size_t kTable = kDirectory + 0xC00;

Bytes blank_sega() {
  Bytes image(kSize, 0);
  for (std::size_t block = 0; block < 160; ++block) {
    image[kTable + block] = 0xFF;
  }
  for (std::size_t block = 80; block < 84; ++block) {
    image[kTable + block] = 0xFE;
  }
  return image;
}

void add_sega_file(Bytes& image, std::uint8_t block = 5) {
  constexpr std::string_view kName = "DATA    ";
  std::ranges::copy(kName, image.begin() + static_cast<std::ptrdiff_t>(kDirectory));
  image[kDirectory + 8] = '.';
  constexpr std::string_view kExtension = "BIN";
  std::ranges::copy(kExtension, image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9));
  image[kDirectory + 12] = block;
  image[kTable + block] = 0xC1;
}

void exercise(const media::FilingSystem& files) {
  const auto free = files.free_bytes();
  CHECK_FALSE((free && *free > kSize));
  const auto entries = files.list();
  for (const auto& file : entries) {
    CHECK(file.size <= 16 * 1024 * 1024);
    const auto data = files.read(file);
    CHECK(data.bytes.size() <= 16 * 1024 * 1024);
  }
}

media::Medium medium_with(const Bytes& image) {
  return media::open_medium(image, "damaged.bin");
}

void require_sega_volume(const media::Medium& medium) {
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  exercise(*medium.volumes[0].files);
}

} // namespace

TEST_CASE("Sega directory of FF bytes is an empty directory", "[media][damage]") {
  Bytes image = blank_sega();
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 4096), 0xFF);
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    CHECK(medium.volumes[0].files->list().empty());
    exercise(*medium.volumes[0].files);
  }
}

TEST_CASE("Sega directory of zero bytes is an empty directory", "[media][damage]") {
  Bytes image = blank_sega();
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 4096), 0);
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    CHECK(medium.volumes[0].files->list().empty());
    exercise(*medium.volumes[0].files);
  }
}

TEST_CASE("Sega a cut map and a cut file data are damaged", "[media][damage]") {
  Bytes image = blank_sega();
  add_sega_file(image);
  image[kTable + 5] = 0xFF;
  const auto medium = medium_with(image);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    require_sega_volume(medium);
  }

  image = blank_sega();
  add_sega_file(image);
  const auto bad = std::make_shared<media::MemorySource>(image, std::vector<media::Range>{{5 * kBlock, kSector}});
  const auto damaged = media::reopen(medium_with(image), bad);
  if (!damaged.volumes.empty() && damaged.volumes[0].files) {
    const auto& files = *damaged.volumes[0].files;
    const auto entries = files.list();
    REQUIRE(entries.size() == 1);
    const auto data = files.read(entries[0]);
    CHECK_FALSE(data.whole());
    CHECK_FALSE(data.bad.empty());
  }
}

TEST_CASE("Sega a self loop, a two block loop and a past end chain are safe", "[media][damage]") {
  SECTION("self") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 5;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("two block loop") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 6;
    image[kTable + 6] = 5;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("past end") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 160;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
}

TEST_CASE("Sega control codes and empty names stay visible", "[media][damage]") {
  Bytes image = blank_sega();
  add_sega_file(image);
  image[kDirectory + 1] = 0x01;
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 12), ' ');
  const auto control = medium_with(image);
  if (!control.volumes.empty() && control.volumes[0].files) {
    const auto entries = control.volumes[0].files->list();
    REQUIRE_FALSE(entries.empty());
    CHECK(entries[0].name == "D{01}TA");
  }

  image = blank_sega();
  add_sega_file(image);
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 8), ' ');
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 9),
                    image.begin() + static_cast<std::ptrdiff_t>(kDirectory + 12), ' ');
  const auto empty = medium_with(image);
  if (!empty.volumes.empty() && empty.volumes[0].files) {
    const auto entries = empty.volumes[0].files->list();
    REQUIRE_FALSE(entries.empty());
    CHECK(entries[0].name.empty());
  }
}

TEST_CASE("Sega largest block and C0 chains do not make a file", "[media][damage]") {
  SECTION("largest block number") {
    Bytes image = blank_sega();
    add_sega_file(image, 0xFF);
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
  SECTION("C0 no-sector chain") {
    Bytes image = blank_sega();
    add_sega_file(image);
    image[kTable + 5] = 0xC0;
    const auto medium = medium_with(image);
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr ||
           medium.volumes[0].files->list().empty()));
  }
}

TEST_CASE("Sega Disk BASIC edit adds, renames and deletes a file", "[media][edit][sega-dos]") {
  Bytes image = blank_sega();
  media::ImageEdit edit(media::open_medium(image, "disk.bin"));
  REQUIRE(edit.can_change(0));
  const auto original_free = edit.medium().volumes[0].files->free_bytes();
  REQUIRE(original_free);

  CHECK_THROWS_AS(edit.add(0, "", {"TOO-LONG-NAME.BIN", {1}, {}, {}}), std::runtime_error);
  CHECK_THROWS_AS(edit.add(0, "", {"DATA.BINARY", {1}, {}, {}}), std::runtime_error);
  CHECK_THROWS_AS(edit.add(0, "", {"DATA", Bytes(kSize + 1, 0x7E), {}, {}}), std::runtime_error);

  Bytes bytes(256);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 5 + 3);
  }
  const auto added = edit.add(0, "", {"DATA.BIN", bytes, {}, {}});
  CHECK(added == "DATA.BIN");

  image = edit.image();
  auto medium = media::open_medium(image, "disk.bin");
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  const auto after_add = medium.volumes[0].files->free_bytes();
  REQUIRE(after_add);
  CHECK(*after_add == *original_free - kBlock);
  const auto entries = medium.volumes[0].files->list();
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].name == "DATA.BIN");
  const auto read = medium.volumes[0].files->read(entries[0]);
  CHECK(read.whole());
  CHECK(read.bytes == bytes);

  media::Faults faults;
  medium.volumes[0].files->check(faults);
  CHECK(faults.found().empty());

  const auto renamed = edit.rename(0, "DATA.BIN", "NEW.BIN");
  CHECK(renamed == "NEW.BIN");
  edit.remove(0, "NEW.BIN");

  image = edit.image();
  medium = media::open_medium(image, "disk.bin");
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  CHECK(medium.volumes[0].files->list().empty());
  const auto at_end = medium.volumes[0].files->free_bytes();
  REQUIRE(at_end);
  CHECK(*at_end == *original_free);

  media::Faults final_faults;
  medium.volumes[0].files->check(final_faults);
  CHECK(final_faults.found().empty());
}
