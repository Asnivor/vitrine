// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace media = vitrine::media;
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kHeader = 16;
constexpr std::size_t kSector = 128;
constexpr std::size_t kEntry = 23;
constexpr std::uint8_t kInUse = 0x08;
constexpr std::uint8_t kFolder = 0x20;

std::uint32_t le16(const Bytes& bytes, std::size_t at) {
  return static_cast<std::uint32_t>(bytes[at]) | static_cast<std::uint32_t>(bytes[at + 1]) << 8;
}

void put_le16(Bytes& bytes, std::size_t at, std::uint32_t value) {
  bytes[at] = static_cast<std::uint8_t>(value);
  bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

std::size_t sector(std::size_t number) {
  return kHeader + (number - 1) * kSector;
}

Bytes blank_sparta() {
  const auto* blank = media::find_blank("sparta");
  REQUIRE(blank != nullptr);
  return media::make_blank(*blank, {});
}

void require_sparta_volume(const media::Medium& medium) {
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes[0].files);
}

void exercise(const media::FilingSystem& files, const media::FileEntry* folder = nullptr, unsigned depth = 0) {
  const auto free = files.free_bytes();
  CHECK_FALSE((free && *free > 16ull * 1024 * 1024 * 1024));
  const auto entries = files.list(folder);
  for (const auto& file : entries) {
    CHECK(file.size <= 16 * 1024 * 1024);
    const auto data = files.read(file);
    CHECK(data.bytes.size() <= 16 * 1024 * 1024);
    CHECK_FALSE(data.bad.size() > 16 * 1024);
    if (file.folder && depth < 8) {
      exercise(files, &file, depth + 1);
    }
  }
}

Bytes add_sparta_file(Bytes image, const char* name, std::size_t size = 300) {
  media::ImageEdit edit(media::open_medium(image, "disk.atr"));
  REQUIRE(edit.can_change(0));
  (void)edit.add(0, "", {name, Bytes(size, 0x5A), {}, {}});
  return edit.image();
}

std::optional<media::FileEntry> find_entry(const media::FilingSystem& files, std::string_view name) {
  const auto entries = files.list();
  const auto found = std::ranges::find_if(entries, [&](const media::FileEntry& e) { return e.name == name; });
  if (found == entries.end()) {
    return std::nullopt;
  }
  return *found;
}

} // namespace

TEST_CASE("SpartaDOS directory cut short is not used", "[media][damage]") {
  Bytes image = blank_sparta();
  put_le16(image, kHeader + 9, 0);
  const auto medium = media::open_medium(image, "disk.atr");
  CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
}

TEST_CASE("SpartaDOS folders never recurse indefinitely", "[media][damage]") {
  Bytes image = blank_sparta();
  media::ImageEdit edit(media::open_medium(image, "disk.atr"));
  REQUIRE(edit.can_change(0));
  const auto folder_name = edit.make_folder(0, "", "SELF");
  image = edit.image();
  const auto folder_medium = media::open_medium(image, "disk.atr");
  require_sparta_volume(folder_medium);
  const auto folder = find_entry(*folder_medium.volumes[0].files, folder_name);
  REQUIRE(folder);
  REQUIRE(folder->folder);
  const auto own = sector(folder->where);
  REQUIRE(own + kEntry <= image.size());
  std::ranges::fill(image.begin() + static_cast<std::ptrdiff_t>(own + kEntry),
                    image.begin() + static_cast<std::ptrdiff_t>(own + kEntry + kEntry), 0);
  image[own + kEntry] = kInUse | kFolder;
  put_le16(image, own + kEntry + 1, static_cast<unsigned>(folder->where));
  put_le16(image, own + kEntry + 3, 23);
  constexpr std::string_view kChildName = "CHILD   ";
  constexpr std::string_view kChildExtension = "   ";
  std::ranges::copy(kChildName, image.begin() + static_cast<std::ptrdiff_t>(own + kEntry + 6));
  std::ranges::copy(kChildExtension, image.begin() + static_cast<std::ptrdiff_t>(own + kEntry + 14));
  const auto self_medium = media::open_medium(image, "disk.atr");
  if (!self_medium.volumes.empty() && self_medium.volumes[0].files) {
    const auto self_folder = find_entry(*self_medium.volumes[0].files, folder_name);
    if (self_folder) {
      exercise(*self_medium.volumes[0].files, &*self_folder);
    }
  }
  exercise(*folder_medium.volumes[0].files, &*folder);
}

TEST_CASE("SpartaDOS largest lengths counts and sector numbers are bounded", "[media][damage]") {
  Bytes image = add_sparta_file(blank_sparta(), "MAX");
  const auto medium = media::open_medium(image, "disk.atr");
  require_sparta_volume(medium);
  const auto file = find_entry(*medium.volumes[0].files, "MAX");
  REQUIRE(file);
  const auto folder = sector(6);
  std::size_t entry_at = 0;
  for (std::size_t at = folder + 23; at + 23 <= folder + kSector; at += 23) {
    if (le16(image, at + 1) == file->where) {
      entry_at = at;
      break;
    }
  }
  REQUIRE(entry_at != 0);
  put_le16(image, entry_at + 3, 0xFFFF);
  image[entry_at + 5] = 0xFF;
  put_le16(image, entry_at + 1, 0xFFFF);
  put_le16(image, kHeader + 13, 0xFFFF);
  const auto damaged = media::open_medium(image, "disk.atr");
  if (!damaged.volumes.empty() && damaged.volumes[0].files) {
    const auto entries = damaged.volumes[0].files->list();
    for (const auto& entry : entries) {
      if (entry.name == "MAX") {
        CHECK(entry.size == 0xFFFFFF);
        const auto data = damaged.volumes[0].files->read(entry);
        CHECK(data.bytes.size() <= 16 * 1024 * 1024);
        CHECK_FALSE(data.whole());
      }
    }
    exercise(*damaged.volumes[0].files);
  }
}

TEST_CASE("SpartaDOS zero sector geometry fields are not opened", "[media][damage]") {
  SECTION("zero sector size") {
    Bytes image = blank_sparta();
    image[kHeader + 31] = 0;
    const auto medium = media::open_medium(image, "disk.atr");
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
  }
  SECTION("zero sectors and zero root map") {
    Bytes image = blank_sparta();
    put_le16(image, kHeader + 9, 0);
    put_le16(image, kHeader + 11, 0);
    put_le16(image, kHeader + 13, 0);
    const auto medium = media::open_medium(image, "disk.atr");
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
  }
  SECTION("zero version") {
    Bytes image = blank_sparta();
    image[kHeader + 32] = 0;
    const auto medium = media::open_medium(image, "disk.atr");
    CHECK((medium.volumes.empty() || medium.volumes[0].files == nullptr));
  }
}
