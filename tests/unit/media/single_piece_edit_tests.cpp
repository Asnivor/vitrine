// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Files added, renamed and deleted on North Star DOS and HP LIF disks, whose files are one piece each, and on the
// TRS-80's: new disks, and real ones (local).

#include "media/check/check.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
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
media::FileEntry entry_of(const media::ImageEdit& edit, const std::string& name) {
  const auto file = media::find_file(files_of(edit), name);
  REQUIRE(file);
  return *file;
}
Bytes bytes_of(const media::ImageEdit& edit, const std::string& name) {
  const auto data = files_of(edit).read(entry_of(edit, name));
  CHECK(data.whole());
  return data.bytes;
}

// A LIF disk of 270K as the HP-85 formats one, with nothing on it.
Bytes empty_lif() {
  Bytes image(1056 * 256);
  constexpr std::uint8_t kHead[] = {0x80, 0, 'E', 'M', 'P', 'T', 'Y', ' ', 0, 0, 0, 2, 0x10, 0, 0, 0, 0, 0, 0, 14};
  std::ranges::copy(kHead, image.begin());
  image[512 + 10] = image[512 + 11] = 0xFF;
  return image;
}

// Every real disk of a folder: a file goes on it and off again, and what was there is as it was.
void try_real_disks(const std::filesystem::path& folder, const std::string& extension, const std::string& system) {
  if (!std::filesystem::exists(folder)) {
    SKIP("no local disks");
  }
  std::vector<std::filesystem::path> paths;
  for (const auto& item : std::filesystem::recursive_directory_iterator(folder)) {
    auto its = item.path().extension().string();
    std::ranges::transform(its, its.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (item.is_regular_file() && its == extension && item.file_size() < 2'000'000) {
      paths.push_back(item.path());
    }
  }
  std::ranges::sort(paths);
  int tried = 0;
  for (const auto& path : paths) {
    if (tried == 60) {
      break;
    }
    std::ifstream in(path, std::ios::binary);
    const auto name = path.filename().string();
    const auto medium = media::open_medium({std::istreambuf_iterator<char>(in), {}}, name);
    if (medium.volumes.empty() || !medium.volumes[0].files || medium.volumes[0].files->name() != system) {
      continue;
    }
    INFO(name);
    media::ImageEdit edit(medium);
    REQUIRE(edit.can_change(0));
    const auto old = files_of(edit).list();
    std::vector<Bytes> contents;
    for (const auto& file : old) {
      contents.push_back(files_of(edit).read(file).bytes);
    }
    const bool sound = media::check_medium(edit.medium()).sound();
    std::string added;
    try {
      added = edit.add(0, "", {"VITRINE", numbers(600, 2), {}, {}});
    } catch (const std::exception&) {
      continue; // it is full
    }
    const media::ImageEdit again(media::open_medium(edit.image(), name));
    const auto now = files_of(again).list();
    REQUIRE(now.size() == old.size() + 1);
    for (std::size_t n = 0, m = 0; n < now.size(); ++n) {
      const auto bytes = files_of(again).read(now[n]).bytes;
      if (now[n].name == added && m != old.size() && now[n].name != old[m].name) {
        const auto own = numbers(600, 2);
        CHECK((bytes.size() >= own.size() && std::equal(own.begin(), own.end(), bytes.begin())));
        continue;
      }
      if (m < old.size()) {
        CHECK(now[n].name == old[m].name);
        const bool same = now[n].directory || bytes == contents[m];
        INFO(now[n].name);
        CHECK(same);
        ++m;
      }
    }
    CHECK((media::check_medium(again.medium()).sound() || !sound));
    edit.remove(0, added);
    CHECK(files_of(edit).list().size() == old.size());
    ++tried;
  }
  WARN(tried << " disks");
  CHECK(tried > 0);
}

} // namespace

TEST_CASE("North Star DOS edit: a file's entry, its kinds, and a gap that is used again", "[media][edit]") {
  media::ImageEdit edit(media::open_medium(media::make_blank(*media::find_blank("northstar"), {}), "a.nsi"));
  const auto before = *files_of(edit).free_bytes();
  CHECK(edit.add(0, "", {"a program", numbers(700, 1), "BASIC", {}}) == "APROGRAM");
  CHECK(edit.add(0, "", {"code", numbers(512, 2), "machine code 2A00", {}}) == "CODE");
  CHECK_THROWS(edit.add(0, "", {"code", numbers(5, 3), {}, {}}));
  CHECK(edit.add(0, "", {"code2", numbers(5, 3), {}, {}}) == "CODE2");
  CHECK(*files_of(edit).free_bytes() == before - 4 * 512);
  CHECK(entry_of(edit, "APROGRAM").kind == "BASIC");
  CHECK(entry_of(edit, "CODE").kind == "machine code 2A00");
  auto whole = numbers(700, 1);
  whole.resize(1024);
  CHECK(bytes_of(edit, "APROGRAM") == whole);
  CHECK(bytes_of(edit, "CODE") == numbers(512, 2));

  const auto place = entry_of(edit, "APROGRAM").where;
  edit.remove(0, "APROGRAM");
  CHECK(edit.rename(0, "CODE2", "last") == "LAST");
  CHECK_THROWS(edit.add(0, "", {"BIG", numbers(180'000, 4), {}, {}}));
  CHECK(edit.add(0, "", {"NEW", numbers(1000, 4), {}, {}}) == "NEW");
  CHECK(entry_of(edit, "NEW").where == place);
  CHECK(bytes_of(edit, "CODE") == numbers(512, 2));
}

TEST_CASE("HP LIF edit: a file's entry, its length in bytes, and a gap that is used again", "[media][edit]") {
  media::ImageEdit edit(media::open_medium(empty_lif(), "a.lif"));
  const auto before = *files_of(edit).free_bytes();
  CHECK(edit.add(0, "", {"Autost", numbers(471, 1), "HP-80 BASIC", {}}) == "Autost");
  CHECK(edit.add(0, "", {"DATA", numbers(600, 2), "HP-80 data, records of 300", {}}) == "DATA");
  CHECK(edit.add(0, "", {"a note.txt", numbers(256, 3), {}, {}}) == "anotetxt");
  CHECK(*files_of(edit).free_bytes() == before - 6 * 256);
  CHECK(bytes_of(edit, "Autost") == numbers(471, 1));
  CHECK(bytes_of(edit, "DATA") == numbers(600, 2));
  CHECK(entry_of(edit, "DATA").kind == "HP-80 data, records of 300");
  const Bytes image = edit.image();
  CHECK(image[512 + 10] == 0xE0);
  CHECK(image[512 + 11] == 0x20);
  CHECK(image[512 + 15] == 16); // behind the directory
  CHECK(image[512 + 19] == 2);
  CHECK(image[512 + 28] == (471 & 0xFF));
  CHECK(image[512 + 31] == 1);
  CHECK(image[512 + 3 * 32 + 10] == 0xFF);

  edit.remove(0, "Autost");
  CHECK(edit.rename(0, "DATA", "MORE") == "MORE");
  CHECK(edit.add(0, "", {"NEW", numbers(400, 4), "HP-80 binary", {}}) == "NEW");
  CHECK(entry_of(edit, "NEW").where == 16 * 256);
  CHECK(files_of(edit).list().size() == 3);
  CHECK(bytes_of(edit, "MORE") == numbers(600, 2));
  CHECK_THROWS(edit.add(0, "", {"BIG", numbers(270'000, 4), {}, {}}));
}

TEST_CASE("North Star DOS edit: real disks are whole afterwards (local)", "[media][edit][local]") {
  try_real_disks(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/s100b/horizon", ".nsi", "North Star DOS");
}

TEST_CASE("HP LIF edit: real disks are whole afterwards (local)", "[media][edit][local]") {
  try_real_disks(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/hp85/disks", ".lif", "HP LIF");
}

TEST_CASE("TRSDOS edit: a file's entry, its hash and the map of granules on a made-up disk", "[media][edit]") {
  // 35 tracks of ten sectors; the directory on track 17, with BOOT/SYS in its first entry
  Bytes image(35 * 10 * 256);
  image[2] = 17;
  const std::size_t directory = 17 * 10 * 256;
  std::fill_n(image.begin() + directory, 256, std::uint8_t{0xFF});
  std::fill_n(image.begin() + directory, 35, std::uint8_t{0xFC});
  image[directory] = 0xFD;
  image[directory + 17] = 0xFF;
  constexpr std::string_view kBoot = "BOOT    SYS";
  image[directory + 256] = 0xA2; // the hash of it, as on every system disk
  image[directory + 512] = 0x5D;
  std::ranges::copy(kBoot, image.begin() + directory + 512 + 5);
  image[directory + 512 + 20] = 5;
  image[directory + 512 + 22] = 0;
  image[directory + 512 + 23] = 0;
  std::fill_n(image.begin() + directory + 512 + 24, 8, std::uint8_t{0xFF});

  media::ImageEdit edit(media::open_medium(image, "a.dsk"));
  CHECK(files_of(edit).name() == "TRSDOS");
  const auto before = *files_of(edit).free_bytes();
  CHECK(edit.rename(0, "BOOT/SYS", "boot.sys") == "BOOT/SYS"); // which gives the hash again
  CHECK(edit.image() == image);

  const Bytes large = numbers(33 * 5 * 256, 1); // more granules than one piece can have
  CHECK(edit.add(0, "", {"a program.cmd", large, {}, {}}) == "APROGRAM/CMD");
  CHECK(edit.add(0, "", {"note.txt", numbers(300, 2), {}, {}}) == "NOTE/TXT");
  CHECK(edit.add(0, "", {"note.txt", numbers(256, 3), {}, {}}) == "NOTE2/TXT");
  CHECK(bytes_of(edit, "APROGRAM/CMD") == large);
  CHECK(bytes_of(edit, "NOTE/TXT") == numbers(300, 2));
  CHECK(bytes_of(edit, "NOTE2/TXT") == numbers(256, 3));
  CHECK(*files_of(edit).free_bytes() == before - 35 * 5 * 256);
  edit.remove(0, "NOTE/TXT");
  edit.remove(0, "NOTE2/TXT");
  CHECK(edit.rename(0, "APROGRAM/CMD", "GAME") == "GAME");
  CHECK(bytes_of(edit, "GAME") == large);
  edit.remove(0, "GAME");
  CHECK(*files_of(edit).free_bytes() == before);
}

TEST_CASE("TRSDOS edit: real disks are whole afterwards (local)", "[media][edit][local]") {
  try_real_disks(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/trs80/tosec", ".dsk", "TRSDOS");
}
