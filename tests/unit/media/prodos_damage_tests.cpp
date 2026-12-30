// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

void put_be16(Bytes& data, std::size_t at, unsigned value) {
  data.at(at) = static_cast<std::uint8_t>(value);
  data.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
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

Bytes add_file(const char* name, std::size_t size) {
  Bytes image = media::make_blank(*media::find_blank("prodos"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.po"));
  (void)edit.add(0, "", {name, Bytes(size, 0x5A), {}, {}});
  return edit.image();
}

} // namespace

TEST_CASE("ProDOS index blocks that point to themselves or past the disk are damaged", "[media][damage]") {
  Bytes image = add_file("CHAIN", 130 * 1024);
  auto medium = media::open_medium(image, "disk.po");
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  const auto entries = medium.volumes[0].files->list();
  const auto entry = std::ranges::find_if(entries, [](const media::FileEntry& f) { return f.name == "CHAIN"; });
  REQUIRE(entry != entries.end());
  REQUIRE(entry->more == 3);
  const auto master = entry->where * 512;
  const auto put_index = [&](std::size_t n, unsigned value) {
    image.at(master + n) = static_cast<std::uint8_t>(value);
    image.at(master + 256 + n) = static_cast<std::uint8_t>(value >> 8);
  };
  put_index(0, static_cast<unsigned>(entry->where));
  put_index(1, 0xFFFF);
  medium = media::open_medium(image, "disk.po");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto damaged_entries = medium.volumes[0].files->list();
    const auto damaged_entry =
        std::ranges::find_if(damaged_entries, [](const media::FileEntry& f) { return f.name == "CHAIN"; });
    if (damaged_entry != damaged_entries.end()) {
      const auto data = medium.volumes[0].files->read(*damaged_entry);
      CHECK_FALSE(data.whole());
    }
  }
}

TEST_CASE("ProDOS folder entry can name itself as a child", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("prodos"), {});
  media::ImageEdit edit(media::open_medium(image, "disk.po"));
  (void)edit.make_folder(0, "", "SELF");
  image = edit.image();
  auto medium = media::open_medium(image, "disk.po");
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
  const auto entries = medium.volumes[0].files->list();
  const auto folder =
      std::ranges::find_if(entries, [](const media::FileEntry& f) { return f.folder && f.name == "SELF"; });
  if (folder != entries.end()) {
    const auto child = 4 + 39;
    const auto at = folder->where * 512 + child;
    if (at + 39 <= image.size()) {
      image.at(at) = 0xD4;
      std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(at + 1),
                        image.begin() + static_cast<std::ptrdiff_t>(at + 16), std::uint8_t{'S'});
      put_be16(image, at + 0x11, static_cast<unsigned>(folder->where));
    }
  }
  medium = media::open_medium(image, "disk.po");
  exercise(medium);
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto folders = medium.volumes[0].files->list();
    const auto found =
        std::ranges::find_if(folders, [](const media::FileEntry& f) { return f.folder && f.name == "SELF"; });
    if (found != folders.end()) {
      (void)medium.volumes[0].files->list(&*found);
    }
  }
}

TEST_CASE("ProDOS directory continuation of every FF byte is harmless", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("prodos"), {});
  std::ranges::fill(image.begin() + 3 * 512, image.begin() + 6 * 512, std::uint8_t{0xFF});
  const auto medium = media::open_medium(image, "disk.po");
  exercise(medium);
}

TEST_CASE("ProDOS directory continuation of every 00 byte is harmless", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("prodos"), {});
  std::ranges::fill(image.begin() + 3 * 512, image.begin() + 6 * 512, std::uint8_t{0x00});
  const auto medium = media::open_medium(image, "disk.po");
  exercise(medium);
}
