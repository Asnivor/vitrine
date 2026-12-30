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
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 512;
constexpr std::size_t kCluster = 1024;
constexpr std::size_t kFat = kSector;
constexpr std::size_t kRoot = kSector + 2 * 3 * kSector;
constexpr std::size_t kData = kRoot + 112 * 32;

[[nodiscard]] Bytes blank() {
  const auto* description = media::find_blank("pc-720");
  REQUIRE(description != nullptr);
  return media::make_blank(*description, {});
}

void exercise(const media::FilingSystem* files) {
  if (files == nullptr) {
    return;
  }
  const auto free = files->free_bytes();
  CHECK(free.has_value());
  if (!free.has_value()) {
    return;
  }
  CHECK(*free <= 737280);
  const auto walk = [&](const auto& self, const media::FileEntry* folder, int depth) -> void {
    if (depth > 32) {
      return;
    }
    const auto list = files->list(folder);
    for (const auto& file : list) {
      const auto read = files->read(file);
      CHECK(read.bytes.size() <= 1024 * 1024);
      if (file.folder) {
        self(self, &file, depth + 1);
      }
    }
  };
  walk(walk, nullptr, 0);
}

} // namespace

TEST_CASE("FAT damage: the root directory is cut short", "[media][damage]") {
  auto image = blank();
  image.resize(kRoot + 112 * 32 - 32);
  const auto files = media::open_fat(std::make_shared<media::MemorySource>(std::move(image)));
  exercise(files.get());
}

TEST_CASE("FAT damage: the allocation table is cut short", "[media][damage]") {
  auto image = blank();
  image.resize(kFat + kSector);
  const auto files = media::open_fat(std::make_shared<media::MemorySource>(std::move(image)));
  exercise(files.get());
}

TEST_CASE("FAT damage: a file's data is cut short", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"DATA", Bytes(1000, 0x5A), {}, {}});
  image = edit.image();
  const auto bad = media::Range{kData + kCluster / 2, kCluster / 2};
  const auto source = std::make_shared<media::MemorySource>(std::move(image), std::vector<media::Range>{bad});
  const auto files = media::open_fat(source);
  REQUIRE((files == nullptr || files->free_bytes().has_value()));
  if (files != nullptr) {
    const auto list = files->list();
    REQUIRE(list.size() == 1);
    const auto read = files->read(list[0]);
    CHECK(read.bytes.size() <= 1024 * 1024);
    CHECK_FALSE(read.whole());
  }
}

TEST_CASE("FAT damage: lengths and starting sectors use their largest values", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"MAX", Bytes(100, 0x55), {}, {}});
  image = edit.image();
  image[kRoot + 28] = 0xFF;
  image[kRoot + 29] = 0xFF;
  image[kRoot + 30] = 0xFF;
  image[kRoot + 31] = 0xFF;
  const auto files = media::open_fat(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE((files == nullptr || files->free_bytes().has_value()));
  if (files != nullptr) {
    const auto list = files->list();
    REQUIRE(list.size() == 1);
    CHECK(list[0].size == 0xFFFFFFFF);
    const auto read = files->read(list[0]);
    CHECK(read.bytes.size() <= 1024 * 1024);
    CHECK_FALSE(read.whole());
  }
}

TEST_CASE("FAT damage: a folder has itself for a child", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  const auto folder = edit.make_folder(0, "", "SELF");
  CHECK(folder == "SELF");
  image = edit.image();
  image[kFat + 3] = 0x02;
  image[kFat + 4] = 0x00;

  const auto folder_files = media::open_fat(std::make_shared<media::MemorySource>(std::move(image)));
  REQUIRE((folder_files == nullptr || folder_files->free_bytes().has_value()));
  if (folder_files != nullptr) {
    const auto top = folder_files->list();
    REQUIRE(top.size() == 1);
    REQUIRE(top[0].folder);
    const auto dot = folder_files->list(&top[0]);
    for (const auto& entry : dot) {
      CHECK(entry.name != "SELF");
      (void)folder_files->read(entry);
    }
  }
}

TEST_CASE("FAT damage: names, geometry and empty or FF directories are hostile", "[media][damage]") {
  auto image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  REQUIRE(edit.medium().volumes.size() == 1);
  REQUIRE(edit.medium().volumes[0].files);
  (void)edit.add(0, "", {"NAME", Bytes(20, 0x66), {}, {}});
  image = edit.image();

  auto controlled = image;
  controlled[kRoot + 0] = 0x01;
  controlled[kRoot + 1] = 0x0A;
  controlled[kRoot + 8] = 0x7F;
  exercise(media::open_fat(std::make_shared<media::MemorySource>(controlled)).get());

  auto empty = image;
  for (std::size_t at = kRoot; at < kRoot + 112 * 32; ++at) {
    empty[at] = 0;
  }
  const auto empty_files = media::open_fat(std::make_shared<media::MemorySource>(empty));
  if (empty_files != nullptr) {
    CHECK(empty_files->list().empty());
  }

  auto ff = image;
  for (std::size_t at = kRoot; at < kRoot + 112 * 32; ++at) {
    ff[at] = 0xFF;
  }
  const auto ff_files = media::open_fat(std::make_shared<media::MemorySource>(ff));
  exercise(ff_files.get());

  auto geometry = image;
  geometry[11] = 0;
  geometry[12] = 0;
  geometry[13] = 0;
  const auto geometry_files = media::open_fat(std::make_shared<media::MemorySource>(geometry));
  exercise(geometry_files.get());
}
