// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Files added, renamed and deleted on a Sedoric disk: a small one made here, and real ones (local).

#include "media/check/check.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kSectors = 17;
constexpr std::size_t kTracks = 42;
constexpr std::size_t kHeader = 256; // the older of the Oric's two kinds of image

std::size_t sector(std::size_t track, std::size_t number) {
  return kHeader + (track * kSectors + number - 1) * kSector;
}

// Track 20 has the settings, the map and the directory; everything else is free.
Bytes empty_disk() {
  Bytes image(kHeader + kTracks * kSectors * kSector);
  constexpr std::string_view kMark = "ORICDISK";
  std::ranges::copy(kMark, image.begin());
  image[8] = 1; // side
  image[12] = kTracks;
  image[16] = kSectors;
  const auto map = sector(20, 2);
  constexpr std::size_t kFree = kTracks * kSectors - 4;
  constexpr std::uint8_t kHead[] = {0xFF, 0, kFree & 0xFF, kFree >> 8, 0, 0, kTracks, kSectors, 1, kTracks};
  std::ranges::copy(kHead, image.begin() + static_cast<std::ptrdiff_t>(map));
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(map + 16), kSector - 16, std::uint8_t{0xFF});
  for (std::size_t n = 20 * kSectors; n < 20 * kSectors + 4; ++n) {
    image[map + 16 + n / 8] &= static_cast<std::uint8_t>(~(1U << (n % 8)));
  }
  image[sector(20, 4) + 2] = 16;
  return image;
}

Bytes numbers(std::size_t size, std::size_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

const media::FilingSystem& files_of(const media::ImageEdit& edit) {
  REQUIRE_FALSE(edit.medium().volumes.empty());
  REQUIRE(edit.medium().volumes[0].files);
  return *edit.medium().volumes[0].files;
}
Bytes bytes_of(const media::ImageEdit& edit, const std::string& name) {
  const auto file = media::find_file(files_of(edit), name);
  REQUIRE(file);
  const auto data = files_of(edit).read(*file);
  CHECK(data.whole());
  return data.bytes;
}

} // namespace

TEST_CASE("Sedoric edit: a file's descriptors, its entry and the map", "[media][edit]") {
  media::ImageEdit edit(media::open_medium(empty_disk(), "a.dsk"));
  const auto before = *files_of(edit).free_bytes();
  const Bytes large = numbers(150 * kSector + 5, 1); // more than one descriptor has places for
  CHECK(edit.add(0, "", {"a picture!.hir", numbers(8000, 3), {}, {}}) == "APICTURE.HIR");
  CHECK(edit.add(0, "", {"large", large, "machine code 0600 AUTO 0700", {}}) == "LARGE.COM");
  CHECK(bytes_of(edit, "APICTURE.HIR") == numbers(8000, 3));
  CHECK(bytes_of(edit, "LARGE.COM") == large);
  CHECK(media::find_file(files_of(edit), "APICTURE.HIR")->kind == "machine code A000");
  CHECK(media::find_file(files_of(edit), "LARGE.COM")->kind == "machine code 0600 AUTO 0700");
  CHECK(*files_of(edit).free_bytes() == before - (33 + 153) * kSector);

  const Bytes image = edit.image();
  const auto directory = sector(20, 4);
  CHECK(image[directory + 2] == 48);
  CHECK(image[directory + 32 + 14] == 153); // 151 of data and two descriptors
  CHECK(image[directory + 32 + 15] == 0x40);
  CHECK(image[sector(20, 2) + 4] == 2);
  // The first file begins with the disk's first sector.
  CHECK(image[kHeader] == 0);
  CHECK(image[kHeader + 2] == 0xFF);
  CHECK(image[kHeader + 10] == 32);
  CHECK(image[kHeader + 12] == 0);
  CHECK(image[kHeader + 13] == 2);

  edit.remove(0, "APICTURE.HIR");
  CHECK_FALSE(media::find_file(files_of(edit), "APICTURE.HIR"));
  CHECK(bytes_of(edit, "LARGE.COM") == large);
  CHECK(edit.rename(0, "LARGE.COM", "small.dat") == "SMALL.DAT");
  CHECK(bytes_of(edit, "SMALL.DAT") == large);
  edit.remove(0, "SMALL.DAT");
  CHECK(*files_of(edit).free_bytes() == before);
  CHECK(edit.image()[directory + 2] == 16);
}

TEST_CASE("Sedoric edit: the directory grows onto its track and shrinks again", "[media][edit]") {
  media::ImageEdit edit(media::open_medium(empty_disk(), "a.dsk"));
  const auto before = *files_of(edit).free_bytes();
  std::vector<std::string> names;
  for (std::size_t n = 0; n < 40; ++n) {
    names.push_back(edit.add(0, "", {"SAME", numbers(300 + n, n), {}, {}}));
  }
  CHECK(names[1] == "SAME2.COM");
  CHECK(names[39] == "SAME40.COM");
  const Bytes image = edit.image();
  CHECK(image[sector(20, 4)] == 20);
  CHECK(image[sector(20, 4) + 1] == 7);
  CHECK(image[sector(20, 4) + 2] == 0); // full
  CHECK(image[sector(20, 7) + 1] == 10);
  CHECK(image[sector(20, 2) + 8] == 3);
  for (std::size_t n = 0; n < names.size(); n += 2) {
    edit.remove(0, names[n]);
  }
  CHECK(files_of(edit).list().size() == 20);
  for (std::size_t n = 1; n < names.size(); n += 2) {
    CHECK(bytes_of(edit, names[n]) == numbers(300 + n, n));
    edit.remove(0, names[n]);
  }
  CHECK(edit.image()[sector(20, 2) + 8] == 1);
  CHECK(*files_of(edit).free_bytes() == before);
}

TEST_CASE("Sedoric edit: a full disk refuses a file and stays as it was", "[media][edit]") {
  media::ImageEdit edit(media::open_medium(empty_disk(), "a.dsk"));
  (void)edit.add(0, "", {"ONE", numbers(65000, 1), {}, {}});
  (void)edit.add(0, "", {"TWO", numbers(65000, 2), {}, {}});
  const Bytes image = edit.image();
  CHECK_THROWS(edit.add(0, "", {"THREE", numbers(65000, 3), {}, {}}));
  CHECK_THROWS(edit.add(0, "", {"HUGE", numbers(70000, 3), {}, {}}));
  CHECK(edit.image() == image);
}

TEST_CASE("Sedoric edit: real disks take files and are whole afterwards (local)", "[media][edit][local]") {
  const auto folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/oric/dsk";
  if (!std::filesystem::exists(folder)) {
    SKIP("no local Oric disks");
  }
  int tried = 0;
  std::vector<std::filesystem::path> paths;
  std::ranges::copy(std::filesystem::directory_iterator(folder), std::back_inserter(paths));
  std::ranges::sort(paths);
  for (const auto& path : paths) {
    if (path.extension() != ".dsk") {
      continue;
    }
    std::ifstream in(path, std::ios::binary);
    const auto medium = media::open_medium({std::istreambuf_iterator<char>(in), {}}, path.filename().string());
    if (medium.volumes.empty() || !medium.volumes[0].files || medium.volumes[0].files->name() != "Sedoric" ||
        *medium.volumes[0].files->free_bytes() < 60 * kSector) {
      continue;
    }
    INFO(path.filename().string());
    media::ImageEdit edit(medium);
    if (!edit.can_change(0)) {
      continue;
    }
    const auto old = files_of(edit).list();
    if (!media::check_medium(edit.medium()).sound()) {
      continue; // files in sectors that are marked as free, which the next file would spoil
    }
    std::vector<Bytes> contents;
    for (const auto& file : old) {
      contents.push_back(files_of(edit).read(file).bytes);
    }
    const auto first = edit.add(0, "", {"VITRINE1", numbers(9000, 1), {}, {}});
    const auto second = edit.add(0, "", {"VITRINE2", numbers(500, 2), {}, {}});
    edit.remove(0, first);
    const media::ImageEdit again(media::open_medium(edit.image(), path.filename().string()));
    CHECK(bytes_of(again, second) == numbers(500, 2));
    const auto now = files_of(again).list();
    REQUIRE(now.size() == old.size() + 1);
    for (std::size_t n = 0; n < old.size(); ++n) {
      CHECK(now[n].name == old[n].name);
      CHECK(files_of(again).read(now[n]).bytes == contents[n]);
    }
    CHECK(media::check_medium(again.medium()).sound());
    ++tried;
  }
  WARN(tried << " disks");
  CHECK(tried > 0);
}
