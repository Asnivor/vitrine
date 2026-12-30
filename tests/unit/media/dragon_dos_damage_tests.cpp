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

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kHeader = 12;
constexpr std::size_t kSector = 256;
constexpr std::size_t kTrackSectors = 18;
constexpr std::size_t kDirectoryTrack = 20;
constexpr std::size_t kEntrySize = 25;
constexpr std::size_t kEntriesPerSector = 10;

[[nodiscard]] Bytes blank() {
  const auto* description = media::find_blank("dragon");
  REQUIRE(description != nullptr);
  return media::make_blank(*description, {});
}

[[nodiscard]] Bytes sectors(const Bytes& image) {
  REQUIRE(image.size() > kHeader);
  return Bytes(image.begin() + static_cast<std::ptrdiff_t>(kHeader), image.end());
}

[[nodiscard]] std::size_t entry_at(std::size_t entry) {
  const auto directory = kDirectoryTrack * kTrackSectors * kSector;
  return directory + (2 + entry / kEntriesPerSector) * kSector + entry % kEntriesPerSector * kEntrySize;
}

} // namespace

TEST_CASE("Dragon DOS damage: a file's data is cut short", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.vdk"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"DATA", Bytes(300, 0x5A), {}, {}});
  image = edit.image();
  auto disk = sectors(image);
  const auto entry = entry_at(0);
  const std::size_t first = static_cast<std::size_t>(disk[entry + 12]) << 8 | disk[entry + 13];
  const std::size_t cut = first * kSector + 128;
  REQUIRE(cut < disk.size());
  disk.resize(cut);
  const auto files = media::open_dragon_dos(std::make_shared<media::MemorySource>(std::move(disk)));
  REQUIRE((files == nullptr || files->free_bytes().has_value()));
  if (files != nullptr) {
    const auto list = files->list();
    REQUIRE(list.size() <= 1);
    for (const auto& file : list) {
      const auto read = files->read(file);
      CHECK(read.bytes.size() <= 1024 * 1024);
      if (file.size == 300) {
        CHECK_FALSE(read.whole());
      }
    }
  }
}

TEST_CASE("Dragon DOS damage: a continuation points to itself", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.vdk"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"LOOP", Bytes(300, 0x33), {}, {}});
  (void)edit.add(0, "", {"VALID", Bytes(300, 0x34), {}, {}});
  image = edit.image();
  auto disk = sectors(image);
  const auto entry = entry_at(0);
  disk[entry] |= 0x20;
  disk[entry + 24] = 0;
  const auto files = media::open_dragon_dos(std::make_shared<media::MemorySource>(disk));
  REQUIRE((files == nullptr || files->free_bytes().has_value()));
  if (files != nullptr) {
    const auto list = files->list();
    for (const auto& file : list) {
      if (file.name == "LOOP") {
        const auto read = files->read(file);
        CHECK_FALSE(read.whole());
        CHECK(read.problem == "its list of sectors doesn't end, or leads off the disk");
      }
    }
  }
}

TEST_CASE("Dragon DOS damage: lengths and sector fields use their largest values", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.vdk"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"MAX", Bytes(300, 0x55), {}, {}});
  image = edit.image();
  auto disk = sectors(image);
  const auto entry = entry_at(0);
  disk[entry + 12] = 0;
  disk[entry + 13] = 1;
  disk[entry + 14] = 1;
  disk[entry + 24] = 0xFF;
  const auto files = media::open_dragon_dos(std::make_shared<media::MemorySource>(disk));
  REQUIRE((files == nullptr || files->free_bytes().has_value()));
  if (files != nullptr) {
    const auto list = files->list();
    for (const auto& file : list) {
      CHECK(file.size <= kSector);
      const auto read = files->read(file);
      CHECK(read.bytes.size() <= kSector);
    }
  }
}

TEST_CASE("Dragon DOS damage: names contain control codes or are empty", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.vdk"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"NAME", Bytes(20, 0x66), {}, {}});
  image = edit.image();

  auto controlled = sectors(image);
  const auto entry = entry_at(0);
  controlled[entry + 1] = 0x01;
  controlled[entry + 2] = 0x0A;
  controlled[entry + 9] = 0x7F;
  const auto controlled_files = media::open_dragon_dos(std::make_shared<media::MemorySource>(controlled));
  if (controlled_files != nullptr) {
    for (const auto& file : controlled_files->list()) {
      CHECK(file.name.find('{') != std::string::npos);
      (void)controlled_files->read(file);
    }
  }

  auto empty = sectors(image);
  for (std::size_t at = entry + 1; at < entry + 12; ++at) {
    empty[at] = 0;
  }
  const auto empty_files = media::open_dragon_dos(std::make_shared<media::MemorySource>(empty));
  if (empty_files != nullptr) {
    for (const auto& file : empty_files->list()) {
      CHECK(file.name.empty());
      (void)empty_files->read(file);
    }
  }
}

TEST_CASE("Dragon DOS damage: the directory is all FF or all zero", "[media][damage]") {
  auto image = blank();
  auto ff = sectors(image);
  const auto directory = kDirectoryTrack * kTrackSectors * kSector;
  for (std::size_t at = directory + 2 * kSector; at < directory + kTrackSectors * kSector; ++at) {
    ff[at] = 0xFF;
  }
  const auto ff_files = media::open_dragon_dos(std::make_shared<media::MemorySource>(ff));
  if (ff_files != nullptr) {
    CHECK(ff_files->list().empty());
  }

  auto zero = sectors(image);
  for (std::size_t at = directory + 2 * kSector; at < directory + kTrackSectors * kSector; ++at) {
    zero[at] = 0;
  }
  const auto zero_files = media::open_dragon_dos(std::make_shared<media::MemorySource>(zero));
  if (zero_files != nullptr) {
    CHECK(zero_files->list().empty());
  }
}
