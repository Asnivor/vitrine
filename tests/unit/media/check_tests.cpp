// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Checking how an image keeps its files, and repairing a copy of it.

#include "media/check/check.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace media = vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes pattern(std::size_t size, int seed) {
  Bytes out(size);
  for (std::size_t i = 0; i < size; ++i) {
    out[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + static_cast<std::size_t>(seed));
  }
  return out;
}

struct Disk {
  std::string name;
  Bytes image;
  std::vector<std::string> files; // their names on it

  [[nodiscard]] media::Medium open() const { return media::open_medium(image, name); }
};

Disk disk_of(const char* kind) {
  const auto* blank = media::find_blank(kind);
  REQUIRE(blank != nullptr);
  Disk disk{"disk." + std::string(blank->extension), {}, {}};
  media::ImageEdit edit(media::open_medium(media::make_blank(*blank, {}), disk.name));
  int seed = 0;
  for (const auto size : {std::size_t{300}, std::size_t{5000}, std::size_t{9000}}) {
    disk.files.push_back(edit.add(0, "", {"file" + std::to_string(++seed), pattern(size, seed), {}, {}}));
  }
  disk.image = edit.image();
  return disk;
}

std::string all_of(const media::CheckReport& report) {
  std::string out;
  for (const auto& line : media::report_lines(report)) {
    out += line + "\n";
  }
  return out;
}

} // namespace

TEST_CASE("Media check: a new disk is sound, and so is one with files on it", "[media][check]") {
  for (const auto& blank : media::blanks()) {
    const auto m = media::open_medium(media::make_blank(blank, {}), "disk." + std::string(blank.extension));
    if (m.volumes.empty() || m.volumes[0].files == nullptr || !m.volumes[0].files->can_change()) {
      continue;
    }
    INFO(std::string(blank.id));
    const auto empty = media::check_medium(m);
    INFO(all_of(empty));
    CHECK(empty.sound());
    CHECK_FALSE(empty.can_repair());
    CHECK(empty.volumes[0].looked == m.volumes[0].files->can_check()); // some are only read so far (backlog 65)
    CHECK(empty.volumes[0].files == 0);

    const auto used = media::check_medium(disk_of(std::string(blank.id).c_str()).open());
    INFO(all_of(used));
    CHECK(used.volumes[0].faults.empty());
    CHECK(used.volumes[0].files == 3);
  }
}

TEST_CASE("Media check: damage done by hand is found and put right, and no file changes", "[media][check]") {
  struct Damage {
    const char* kind;
    std::uint64_t at;
    Bytes bytes;
  };
  const std::vector<Damage> all = {
      {"pc-720", 512 + 750, {0xFF, 0x0F}},               // a cluster in use that no file has, in one table only
      {"pc-720", 512 + 3, {0xF7, 0x0F}},                 // the first file's chain, in one table only
      {"amiga", 881 * 512 + 40, {0, 0, 0, 0}},           // the map, whose sum is then wrong too
      {"c64", 357 * 256 + 4, {0, 0, 0, 0}},              // track 1 full
      {"apple2", 17 * 16 * 256 + 0x38 + 30 * 4, {0, 0}}, // track 30 full
      {"prodos", 6 * 512 + 20, {0, 0}},                  // blocks 160 to 175
      {"atari", 359 * 128 + 10 + 60, {0, 0}},            // sectors 480 to 495
      {"trdos", 8 * 256 + 0xE5, {0x00, 0x0A}},           // every sector free, those with files too
  };
  for (const auto& damage : all) {
    INFO(damage.kind << " at " << damage.at);
    auto disk = disk_of(damage.kind);
    media::ImageEdit edit(disk.open());
    edit.write(damage.at, damage.bytes);
    const auto broken = media::open_medium(edit.image(), disk.name);
    const auto found = media::check_medium(broken);
    CHECK_FALSE(found.volumes[0].faults.empty());
    REQUIRE(found.can_repair());

    const auto repaired = media::repair_medium(broken);
    INFO(all_of(found) << all_of(repaired.left));
    CHECK(repaired.left.sound());
    CHECK(repaired.left.volumes[0].faults.empty());
    const auto now = media::open_medium(repaired.image, disk.name);
    const auto& files = *now.volumes[0].files;
    const auto old = disk.open();
    for (const auto& name : disk.files) {
      INFO(name);
      const auto before = media::find_file(*old.volumes[0].files, name);
      const auto after = media::find_file(files, name);
      REQUIRE(before);
      REQUIRE(after);
      CHECK(files.read(*after).bytes == old.volumes[0].files->read(*before).bytes);
    }
  }
}

TEST_CASE("Media check: two files on the same block are parted", "[media][check]") {
  const auto disk = disk_of("plus3");
  constexpr std::uint64_t kDirectory = 9 * 512; // after the reserved track
  media::ImageEdit edit(disk.open());
  const auto first = edit.medium().sectors->bytes(kDirectory + 16, 1);
  edit.write(kDirectory + 32 + 16, first); // the second file begins where the first is
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.sound());
  REQUIRE(found.can_repair());
  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
  CHECK(repaired.left.sound());
  CHECK(repaired.left.volumes[0].files == 3);
}

TEST_CASE("Media check: a file of GEOS's on a ProDOS disk isn't damaged", "[media][check]") {
  const auto disk = disk_of("prodos");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kEntry = 2 * 512 + 4 + 2 * 39; // the second file, which has a list of its blocks
  constexpr std::uint64_t kAbout = 100;                  // a free block, for what GEOS keeps about the file
  const auto& image = disk.image;
  const auto byte = [&](std::uint64_t at) { return image.at(static_cast<std::size_t>(at)); };
  const std::uint64_t list = (byte(kEntry + 0x11) | byte(kEntry + 0x12) << 8) * 512u;
  edit.write(kEntry + 0x10, Bytes{0x80});
  edit.write(kEntry + 0x1F, Bytes{static_cast<std::uint8_t>(kAbout), 0});
  edit.write(kEntry + 0x13, Bytes{static_cast<std::uint8_t>(byte(kEntry + 0x13) + 1)});
  edit.write(list + 255, Bytes{0x88}); // its length, where a list has its last number: no block of the disk
  edit.write(list + 511, Bytes{0x13});
  constexpr std::uint64_t kMap = 6 * 512 + kAbout / 8;
  edit.write(kMap, Bytes{static_cast<std::uint8_t>(byte(kMap) & ~(0x80 >> kAbout % 8))});

  const auto report = media::check_medium(media::open_medium(edit.image(), disk.name));
  INFO(all_of(report));
  CHECK(report.volumes[0].faults.empty());
}

TEST_CASE("Media check: a name put in a directory for show is no damage", "[media][check]") {
  const auto disk = disk_of("c64");
  media::ImageEdit edit(disk.open());
  edit.write(358 * 256 + 3, Bytes{18, 0}); // the first file is said to start in the directory's own track
  const auto report = media::check_medium(media::open_medium(edit.image(), disk.name));
  INFO(all_of(report));
  CHECK(report.sound());
  CHECK(all_of(report).find("for show") != std::string::npos);
}

TEST_CASE("Media check: whatever is on a disk, looking and repairing come to an end", "[media][check]") {
  std::mt19937 random(1); // the same damage every time
  for (const auto* kind : {"pc-720", "amiga", "amiga-ofs", "c64", "1581", "plus3", "cpc", "trdos", "plusd", "bbc",
                           "apple2", "prodos", "atari"}) {
    const auto disk = disk_of(kind);
    const auto sound = disk.open();
    // where its lists are: what is anywhere but among the zeros
    std::vector<std::size_t> used;
    const auto all = sound.sectors->bytes(0, static_cast<std::size_t>(sound.sectors->size()));
    for (std::size_t i = 0; i < all.size(); ++i) {
      if (all[i] != 0 && all[i] != 0xE5) {
        used.push_back(i);
      }
    }
    for (int round = 0; round < 25; ++round) {
      INFO(kind << ", round " << round);
      media::ImageEdit edit(sound);
      for (int n = 0; n < 6; ++n) {
        const Bytes one = {static_cast<std::uint8_t>(random())};
        edit.write(used[random() % used.size()], one);
      }
      const auto broken = media::open_medium(edit.image(), disk.name);
      const auto found = media::check_medium(broken);
      if (!found.can_repair()) {
        continue;
      }
      try {
        const auto repaired = media::repair_medium(broken);
        CHECK(repaired.image.size() == disk.image.size());
      } catch (const std::runtime_error&) { // it says that it can't, which will do
      }
    }
  }
}
