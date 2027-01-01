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
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

Bytes blank_exeldos() {
  constexpr std::size_t kSector = 256;
  constexpr std::size_t kUnit = 512;
  constexpr std::size_t kTracks = 80;
  constexpr std::size_t kTrackSectors = 16;
  constexpr std::size_t kSide = kTracks * kTrackSectors * kSector;
  Bytes image(kSide);
  image[0] = 0xA5;
  image[1] = 0x5A;
  image[2] = 0x55;
  image[3] = 0xAA;
  image[4] = 0x00;
  image[5] = 0xFF;
  image[kUnit] = 0xD0;
  image[kUnit + 1] = 0x0D;
  image[16] = 0x03;
  return image;
}

Bytes numbers(std::size_t size) {
  Bytes out(size);
  for (std::size_t i = 0; i < size; ++i) {
    out[i] = static_cast<std::uint8_t>(i * 7 + i / 251);
  }
  return out;
}

} // namespace

TEST_CASE("ExelDOS edit: add, read, rename and delete restore free space", "[media][exeldos-edit]") {
  Bytes image = blank_exeldos();
  media::ImageEdit edit(media::open_medium(image, "disk.fd"));
  REQUIRE_FALSE(edit.medium().volumes.empty());
  REQUIRE(edit.medium().volumes[0].files);
  CHECK(edit.medium().volumes[0].files->can_change());
  CHECK(edit.medium().volumes[0].files->can_check());
  const auto free = edit.medium().volumes[0].files->free_bytes();
  REQUIRE(free);

  const Bytes data = numbers(700);
  CHECK(edit.add(0, "", {"DATA", data, {}, {}}) == "DATA");
  image = edit.image();
  auto medium = media::open_medium(image, "disk.fd");
  REQUIRE(medium.volumes[0].files);
  const auto added = media::find_file(*medium.volumes[0].files, "DATA");
  REQUIRE(added);
  const auto read = medium.volumes[0].files->read(*added);
  REQUIRE(read.whole());
  CHECK(read.bytes == data);
  CHECK(media::check_medium(medium).volumes[0].faults.empty());

  CHECK(edit.rename(0, "DATA", "RENAMED.TXT") == "RENAMED.TXT");
  image = edit.image();
  medium = media::open_medium(image, "disk.fd");
  const auto renamed = media::find_file(*medium.volumes[0].files, "RENAMED.TXT");
  REQUIRE(renamed);
  const auto renamed_data = medium.volumes[0].files->read(*renamed);
  REQUIRE(renamed_data.whole());
  CHECK(renamed_data.bytes == data);
  CHECK(media::check_medium(medium).volumes[0].faults.empty());

  edit.remove(0, "RENAMED.TXT");
  image = edit.image();
  medium = media::open_medium(image, "disk.fd");
  CHECK_FALSE(media::find_file(*medium.volumes[0].files, "RENAMED.TXT"));
  REQUIRE(medium.volumes[0].files->free_bytes());
  CHECK(*medium.volumes[0].files->free_bytes() == *free);
  CHECK(media::check_medium(medium).volumes[0].faults.empty());
}

TEST_CASE("ExelDOS edit: names and sizes that cannot be held are refused", "[media][exeldos-edit]") {
  media::ImageEdit edit(media::open_medium(blank_exeldos(), "disk.fd"));
  CHECK_THROWS_AS(edit.add(0, "", {"TOO-LONG-FOR-EXELDOS", {1}, {}, {}}), std::runtime_error);
  CHECK_THROWS_AS(edit.add(0, "", {"DATA.1234", {1}, {}, {}}), std::runtime_error);
}

TEST_CASE("ExelDOS edit: on a real disk the other files stay as they were (local)", "[media][exeldos-edit][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/exl100/disks/games.fd";
  if (!std::filesystem::exists(path)) {
    SKIP("needs an ExelDOS disk in tests/data/local");
  }
  std::ifstream in(path, std::ios::binary);
  const Bytes before{std::istreambuf_iterator<char>(in), {}};
  media::ImageEdit edit(media::open_medium(before, "games.fd"));
  const auto names = [&] {
    std::vector<std::string> out;
    for (const auto& file : edit.medium().volumes[0].files->list()) {
      out.push_back(file.name);
    }
    return out;
  };
  const auto old = names();
  const auto free = *edit.medium().volumes[0].files->free_bytes();
  if (free < 4096) {
    edit.remove(0, old.front());
  }
  const auto kept = names();
  CHECK(edit.add(0, "", {"NEW.BAS", numbers(1000), {}, {}}) == "NEW.BAS");
  CHECK(names().size() == kept.size() + 1);
  const auto medium = media::open_medium(edit.image(), "games.fd"); // (which reads every file back)
  CHECK(media::check_medium(medium).volumes[0].faults.empty());
  edit.remove(0, "NEW.BAS");
  CHECK(names() == kept);
}
