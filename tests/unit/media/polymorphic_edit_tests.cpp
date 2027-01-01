// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/check.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSector = 256;
constexpr std::size_t kDirectory = 4 * kSector;
constexpr std::size_t kSectors = 350;

Bytes numbers(std::size_t size, std::uint8_t seed) {
  Bytes bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return bytes;
}

Bytes padded_numbers(std::size_t size, std::uint8_t seed) {
  Bytes bytes = numbers(size, seed);
  bytes.resize((size + kSector - 1) / kSector * kSector);
  return bytes;
}

Bytes empty_disk() {
  Bytes image(kSectors * kSector, 0);
  image[1] = 'T';
  for (std::size_t at = 2; at < 9; ++at) {
    image[at] = ' ';
  }
  image[9] = 0;
  image[11] = 15;
  image[12] = 0x28;
  image[13] = 4;
  image[14] = 0;
  image[kDirectory - 1] = 0;
  return image;
}

const media::FilingSystem& files_of(const media::ImageEdit& edit) {
  REQUIRE_FALSE(edit.medium().volumes.empty());
  REQUIRE(edit.medium().volumes[0].files);
  return *edit.medium().volumes[0].files;
}

media::FileEntry entry_of(const media::ImageEdit& edit, const std::string& name) {
  const auto file = media::find_file(files_of(edit), name);
  REQUIRE(file);
  return *file;
}

Bytes reopened(media::ImageEdit& edit) {
  Bytes image = edit.image();
  const auto medium = media::open_medium(image, "disk.pm");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files);
  return image;
}

} // namespace

TEST_CASE("System 88 edit: add, read, rename and delete", "[media][edit][polymorphic]") {
  media::ImageEdit edit(media::open_medium(empty_disk(), "disk.pm"));
  REQUIRE(edit.can_change(0));
  const auto before = *files_of(edit).free_bytes();

  CHECK(edit.add(0, "", {"added.bi", numbers(600, 1), {}, {}}) == "ADDED.BI");
  Bytes image = reopened(edit);
  media::ImageEdit again(media::open_medium(image, "disk.pm"));
  const auto file = entry_of(again, "ADDED.BI");
  const auto read = files_of(again).read(file);
  CHECK(read.whole());
  CHECK(read.bytes == padded_numbers(600, 1));

  CHECK(edit.rename(0, "ADDED.BI", "renamed") == "RENAMED.BI");
  image = reopened(edit);
  media::ImageEdit renamed(media::open_medium(image, "disk.pm"));
  CHECK(files_of(renamed).read(entry_of(renamed, "RENAMED.BI")).bytes == padded_numbers(600, 1));

  edit.remove(0, "RENAMED.BI");
  image = reopened(edit);
  media::ImageEdit deleted(media::open_medium(image, "disk.pm"));
  CHECK(files_of(deleted).list().empty());
  CHECK(*files_of(deleted).free_bytes() == before);
  CHECK(media::check_medium(deleted.medium()).sound());
}

TEST_CASE("System 88 edit: a real disk's directory is kept as the machine keeps it (local)",
          "[media][edit][polymorphic][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/poly88/disks/SYSTEM.PM";
  if (!std::filesystem::exists(path)) {
    SKIP("needs a disk of System 88 in tests/data/local");
  }
  std::ifstream in(path, std::ios::binary);
  const Bytes before{std::istreambuf_iterator<char>(in), {}};
  media::ImageEdit edit(media::open_medium(before, "disk.pm"));
  const auto old_files = files_of(edit).list().size();
  CHECK(edit.add(0, "", {"added.bs", numbers(600, 1), {}, {}}) == "ADDED.BS");
  const Bytes after = edit.image();
  CHECK(after[9] == before[9] + 1);                          // the entries
  const auto word = [](const Bytes& d, std::size_t at) { return d[at] | d[at + 1] << 8; };
  CHECK(word(after, 11) == word(before, 11) + 1 + 5 + 2 + 8); // where they end in memory
  CHECK(word(after, 13) == word(before, 13) + 3);             // the next free sector
  CHECK(media::check_medium(media::open_medium(after, "disk.pm")).sound());
  CHECK(edit.add(0, "WP.DX", {"inside.tx", numbers(10, 2), {}, {}}) == "INSIDE.TX");
  edit.remove(0, "ADDED.BS");
  const Bytes end = edit.image();
  CHECK(word(end, 13) == word(before, 13) + 4); // (a deleted file's sectors stay until the disk is packed)
  CHECK(files_of(edit).list().size() == old_files);
}
