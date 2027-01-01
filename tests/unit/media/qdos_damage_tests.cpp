// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

void put_be16(Bytes& data, std::size_t at, unsigned value) {
  data.at(at) = static_cast<std::uint8_t>(value >> 8);
  data.at(at + 1) = static_cast<std::uint8_t>(value);
}

void put_be32(Bytes& data, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    data.at(at + i) = static_cast<std::uint8_t>(value >> (24 - 8 * i));
  }
}

void put(Bytes& data, std::size_t at, std::string_view text) {
  std::ranges::copy(text, data.begin() + static_cast<std::ptrdiff_t>(at));
}

std::size_t floppy_sector(const Bytes& image, std::size_t sector) {
  constexpr std::size_t kSector = 512;
  constexpr std::size_t kCylinder = 18;
  constexpr std::size_t kTrack = 9;
  constexpr std::size_t kSkew = 5;
  const auto cylinder = sector / kCylinder;
  const auto o = image.at(40 + sector % kCylinder);
  const auto place =
      (cylinder * kCylinder + ((o & 0x80) != 0 ? kTrack : 0) + ((o & 0x7F) + cylinder * kSkew) % kTrack) * kSector;
  return place;
}

void exercise(const media::Medium& medium) {
  for (const auto& volume : medium.volumes) {
    if (!volume.files) {
      continue;
    }
    const auto& files = *volume.files;
    const auto free = files.free_bytes();
    if (free) {
      CHECK(*free <= medium.size);
    }
    const auto entries = files.list();
    for (const auto& entry : entries) {
      try {
        const auto read = files.read(entry);
        CHECK(read.bytes.size() <= medium.size);
      } catch (const std::runtime_error&) {
      }
    }
  }
}

Bytes blank() {
  return media::make_blank(*media::find_blank("ql"), {});
}

Bytes with_file(std::size_t size) {
  Bytes image = blank();
  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  (void)edit.add(0, "", {"DATA", Bytes(size, 0x3C), {}, {}});
  return edit.image();
}

} // namespace

TEST_CASE("QDOS directory cut short leaves no more than a bounded volume", "[media][damage]") {
  Bytes image = blank();
  image.resize(3 * 512);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
}

TEST_CASE("QDOS allocation map cut short leaves no more than a bounded volume", "[media][damage]") {
  Bytes image = blank();
  image.resize(96 + 300);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
}

TEST_CASE("QDOS file data cut short is marked bad", "[media][damage]") {
  Bytes image = with_file(1000);
  image.resize(image.size() - 512);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto entries = medium.volumes[0].files->list();
    for (const auto& entry : entries) {
      const auto data = medium.volumes[0].files->read(entry);
      if (entry.name == "DATA" && entry.size != 0) {
        CHECK_FALSE(data.whole());
      }
    }
  }
}

TEST_CASE("QDOS map entries that repeat or point past 4095 are bounded", "[media][damage]") {
  Bytes image = with_file(1200);
  const std::size_t map = 96;
  for (std::size_t unit = 2; unit < 5; ++unit) {
    const std::size_t at = map + unit * 3;
    image.at(at) = 0x10;
    image.at(at + 1) = unit == 4 ? 0xFF : 0;
    image.at(at + 2) = unit == 4 ? 0xFF : static_cast<std::uint8_t>(unit - 2);
  }
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto entries = medium.volumes[0].files->list();
    const auto entry = std::ranges::find_if(entries, [](const media::FileEntry& f) { return f.name == "DATA"; });
    if (entry != entries.end()) {
      const auto data = medium.volumes[0].files->read(*entry);
      CHECK_FALSE(data.whole());
    }
  }
}

TEST_CASE("QDOS folder entry can name itself as a child", "[media][damage]") {
  Bytes image = blank();
  put_be16(image, 34, 0);
  put_be16(image, 36, 192);
  const std::size_t directory = 3 * 512;
  put_be32(image, directory + 64, 64);
  image.at(directory + 69) = 0xFF;
  put_be16(image, directory + 78, 4);
  image.at(directory + 80) = 'S';
  image.at(directory + 81) = 'E';
  image.at(directory + 82) = 'L';
  image.at(directory + 83) = 'F';
  put_be16(image, directory + 122, 1);
  const std::size_t unit = 2;
  const std::size_t map = 96 + unit * 3;
  image.at(map) = 0x10;
  image.at(map + 1) = 0;
  image.at(map + 2) = 0;
  const std::size_t child = 512;
  put_be32(image, child, 64);
  image.at(child + 5) = 0xFF;
  put_be16(image, child + 14, 4);
  for (std::size_t i = 0; i < 4; ++i) {
    image.at(child + 16 + i) = "SELF"[i];
  }
  put_be16(image, child + 58, 1);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto entries = medium.volumes[0].files->list();
    const auto folder =
        std::ranges::find_if(entries, [](const media::FileEntry& f) { return f.folder && f.name == "SELF"; });
    if (folder != entries.end()) {
      (void)medium.volumes[0].files->list(&*folder);
    }
  }
}

TEST_CASE("QDOS largest entry size and letters stay within the source", "[media][damage]") {
  Bytes image = blank();
  const std::size_t entry = 512 + 64;
  put_be32(image, entry, 0xFFFFFFFF);
  image.at(entry + 5) = 0;
  put_be16(image, entry + 14, 36);
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(entry + 16),
                    image.begin() + static_cast<std::ptrdiff_t>(entry + 52), std::uint8_t{0x7F});
  put_be16(image, entry + 58, 0xFFFF);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto free = medium.volumes[0].files->free_bytes();
    if (free) {
      CHECK(*free <= 737280);
    }
  }
}

TEST_CASE("QDOS control codes and empty names are skipped or shown safely", "[media][damage]") {
  Bytes image = blank();
  put_be16(image, 34, 0);
  put_be16(image, 36, 192);
  const std::size_t first = 512 + 64;
  put_be32(image, first, 64);
  put_be16(image, first + 14, 0);
  const std::size_t second = first + 64;
  put_be32(image, second, 64);
  put_be16(image, second + 14, 8);
  put_be32(image, second + 16, 0x0A1B0C1D);
  put_be32(image, second + 20, 0x7F20207E);
  const auto medium = media::open_medium(image, "disk.img");
  exercise(medium);
}

TEST_CASE("QDOS edit: files in a folder grow and shrink its directory", "[media][qdos-edit]") {
  Bytes image = blank();
  put_be16(image, 34, 0);
  put_be16(image, 36, 192);

  const std::size_t directory = floppy_sector(image, 3);
  put_be32(image, directory + 64, 128);
  image.at(directory + 69) = 0xFF;
  put_be16(image, directory + 78, 4);
  put(image, directory + 80, "WORK");
  put_be16(image, directory + 122, 1);

  const std::size_t unit = 7;
  const std::size_t map = 96 + unit * 3;
  image.at(map) = 0x10;
  image.at(map + 1) = 0;
  image.at(map + 2) = 0;
  image.at(map + 3) = 0x10;
  image.at(map + 4) = 0;
  image.at(map + 5) = 1;

  const std::size_t folder = floppy_sector(image, 21);
  put_be32(image, folder, 128);
  image.at(folder + 5) = 0xFF;
  put_be16(image, folder + 14, 4);
  put(image, folder + 16, "WORK");
  put_be16(image, folder + 58, 1);

  media::ImageEdit edit(media::open_medium(image, "disk.img"));
  REQUIRE(edit.medium().volumes[0].files);
  CHECK(edit.medium().volumes[0].files->can_change());

  const media::NewFile inside{"inside", {1, 2, 3}, {}, {}};
  CHECK(edit.add(0, "WORK", inside) == "inside");
  Bytes changed = edit.image();
  const auto medium = media::open_medium(changed, "disk.img");
  REQUIRE(medium.volumes[0].files);
  const auto found = media::find_file(*medium.volumes[0].files, "WORK/inside");
  REQUIRE(found);
  const auto read = medium.volumes[0].files->read(*found);
  REQUIRE(read.whole());
  CHECK(read.bytes == Bytes{1, 2, 3});

  CHECK(edit.rename(0, "WORK/inside", "renamed") == "renamed");
  changed = edit.image();
  const auto renamed_medium = media::open_medium(changed, "disk.img");
  const auto renamed = media::find_file(*renamed_medium.volumes[0].files, "WORK/renamed");
  REQUIRE(renamed);
  const auto renamed_data = renamed_medium.volumes[0].files->read(*renamed);
  REQUIRE(renamed_data.whole());
  CHECK(renamed_data.bytes == Bytes{1, 2, 3});

  edit.replace(0, "WORK/renamed", {4, 5, 6, 7});
  changed = edit.image();
  const auto replaced_medium = media::open_medium(changed, "disk.img");
  const auto replaced = media::find_file(*replaced_medium.volumes[0].files, "WORK/renamed");
  REQUIRE(replaced);
  const auto replaced_data = replaced_medium.volumes[0].files->read(*replaced);
  REQUIRE(replaced_data.whole());
  CHECK(replaced_data.bytes == Bytes{4, 5, 6, 7});

  edit.remove(0, "WORK/renamed");
  changed = edit.image();
  const auto removed_medium = media::open_medium(changed, "disk.img");
  CHECK_FALSE(media::find_file(*removed_medium.volumes[0].files, "WORK/renamed"));

  const auto folder_entry = removed_medium.volumes[0].files->list();
  const auto shown = std::ranges::find_if(
      folder_entry, [](const media::FileEntry& entry) { return entry.folder && entry.name == "WORK"; });
  REQUIRE(shown != folder_entry.end());
  CHECK(shown->size == 0);
  CHECK(removed_medium.volumes[0].files->list(&*shown).empty());
}
