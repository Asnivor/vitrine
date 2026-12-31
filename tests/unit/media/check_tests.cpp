// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Checking how an image keeps its files, and repairing a copy of it.

#include "media/check/check.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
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

// Memory cards and consoles' memories hold saved games, no other files. Their own tests have those.
static bool takes_saves_alone(std::string_view id) {
  return id == "psx-card" || id == "vmu" || id.starts_with("mega-cd-") || id.starts_with("saturn-");
}

TEST_CASE("Media check: a new disk is sound, and so is one with files on it", "[media][check]") {
  for (const auto& blank : media::blanks()) {
    const auto m = media::open_medium(media::make_blank(blank, {}), "disk." + std::string(blank.extension));
    if (m.volumes.empty() || m.volumes[0].files == nullptr || !m.volumes[0].files->can_change()) {
      continue;
    }
    if (takes_saves_alone(blank.id)) {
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

TEST_CASE("Media check: Opus Discovery directory end is counted and repaired", "[media][check][opus]") {
  auto disk = disk_of("opd");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kBlock = 256;
  constexpr std::uint64_t kEntry = 16;
  std::uint64_t terminator = kBlock;
  const auto& image = edit.image();
  for (std::uint64_t at = kBlock; at + kEntry <= image.size(); at += kEntry) {
    if (image[static_cast<std::size_t>(at + 4)] == 0xFF && image[static_cast<std::size_t>(at + 5)] == 0xFF) {
      terminator = at;
      break;
    }
  }
  // The 16-byte terminator has its start block at directory entry +2.
  // Put 718 instead of the 40-track disk's end block 719.
  edit.write(terminator + 2, Bytes{0xCE, 0x02});

  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: a ZX Microdrive file with no last record is given one", "[media][check][mdr]") {
  auto disk = disk_of("mdr");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kSector = 543;
  constexpr std::uint64_t kDescriptor = 15;
  std::uint64_t descriptor = 0;
  for (std::uint64_t at = 0; at + kSector <= edit.image().size(); at += kSector) {
    const auto& image = edit.image();
    if ((image[static_cast<std::size_t>(at + kDescriptor)] & 2U) != 0 &&
        std::equal(image.begin() + static_cast<std::ptrdiff_t>(at + kDescriptor + 4),
                   image.begin() + static_cast<std::ptrdiff_t>(at + kDescriptor + 9), std::string("file2").begin())) {
      descriptor = at + kDescriptor;
      break;
    }
  }
  REQUIRE(descriptor != 0);
  // A record's descriptor is 15 bytes at the sector's byte 15: bit 1 of the first marks the last one, and the 15th is
  // the sum.
  edit.write(descriptor, Bytes{static_cast<std::uint8_t>(edit.image()[static_cast<std::size_t>(descriptor)] & ~2U)});
  unsigned sum = 0;
  const auto& damaged = edit.image();
  for (std::uint64_t at = descriptor; at < descriptor + 14; ++at) {
    sum = (sum + damaged[static_cast<std::size_t>(at)]) % 255;
  }
  edit.write(descriptor + 14, Bytes{static_cast<std::uint8_t>(sum)});

  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: an MDOS sector-table entry is found and put right", "[media][check]") {
  const auto disk = disk_of("d80");
  media::ImageEdit edit(disk.open());
  // Sector 43 is free after the three files. Sector 43 is odd in the 341-entry table:
  // its low byte is at the image's sector-table offset 512 + 21 * 3 + 2,
  // and the shared high byte is at +1.
  edit.write(512 + 21 * 3 + 1, Bytes{0x0E});
  edit.write(512 + 21 * 3 + 2, Bytes{0x00});

  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: a FLEX free-sector count is found and put right", "[media][check]") {
  const auto disk = disk_of("flex");
  media::ImageEdit edit(disk.open());
  // The free-sector count is two bytes at system-record offset 33: track 0, sector 3,
  // beginning at image offset 512 + 33.
  edit.write(512 + 33, Bytes{0, 0});

  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: QDOS floppy map damage is found and put right", "[media][check][qdos]") {
  auto disk = disk_of("ql");
  media::ImageEdit edit(disk.open());
  std::size_t unit = 0; // the first free one
  while (disk.image.at(96 + unit * 3) != 0xFD) {
    ++unit;
  }
  edit.write(96 + unit * 3, Bytes{0, 0, 0}); // the directory's, which has its unit already

  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(found) << all_of(repaired.left));
  CHECK(repaired.left.sound());
  CHECK(repaired.left.volumes[0].faults.empty());
  const auto now = media::open_medium(repaired.image, disk.name);
  const auto old = disk.open();
  for (const auto& name : disk.files) {
    const auto before = media::find_file(*old.volumes[0].files, name);
    const auto after = media::find_file(*now.volumes[0].files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(now.volumes[0].files->read(*after).bytes == old.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: QDOS microdrive map damage is found and put right", "[media][check][qdos]") {
  auto disk = disk_of("ql-mdv");
  media::ImageEdit edit(disk.open());
  constexpr std::size_t kData = 52, kLength = 686, kNumber = 13;
  std::size_t map = 0; // in sector 0
  while (disk.image.at(map + kNumber) != 0) {
    map += kLength;
  }
  map += kData;
  std::size_t unit = 0; // the first free one
  while (disk.image.at(map + unit * 2) != 0xFD) {
    ++unit;
  }
  edit.write(map + unit * 2, Bytes{0x70, 0}); // a file that isn't there
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(found) << all_of(repaired.left));
  CHECK(repaired.left.sound());
  CHECK(repaired.left.volumes[0].faults.empty());
  const auto now = media::open_medium(repaired.image, disk.name);
  const auto old = disk.open();
  for (const auto& name : disk.files) {
    const auto before = media::find_file(*old.volumes[0].files, name);
    const auto after = media::find_file(*now.volumes[0].files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(now.volumes[0].files->read(*after).bytes == old.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: Color Computer Disk BASIC repairs a damaged block table", "[media][check][coco]") {
  const auto disk = disk_of("coco");
  media::ImageEdit edit(disk.open());
  constexpr std::size_t kTable = 307 * 256;
  std::size_t block = 0; // the first free one
  while (disk.image.at(kTable + block) != 0xFF) {
    ++block;
  }
  edit.write(kTable + block, Bytes{0xC1});
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: SpartaDOS repairs a damaged sector map", "[media][check][sparta]") {
  const auto disk = disk_of("sparta");
  media::ImageEdit edit(disk.open());
  constexpr std::size_t kHeader = 16;
  constexpr std::size_t kSector = 128;
  constexpr std::size_t kMapSector = 4;
  constexpr std::size_t kFolderSector = 6;
  constexpr std::size_t kEntry = 23;
  const auto& image = disk.image;
  const auto folder = kHeader + (kFolderSector - 1) * kSector;
  const auto entry = folder + kEntry;
  const auto map = std::uint64_t{image.at(entry + 1)} | std::uint64_t{image.at(entry + 2)} << 8;
  const auto map_byte = kHeader + (map - 1) * kSector;
  const auto data_sector = std::uint64_t{image.at(static_cast<std::size_t>(map_byte + 4))} |
                           std::uint64_t{image.at(static_cast<std::size_t>(map_byte + 5))} << 8;
  const auto at = (kMapSector - 1) * kSector + data_sector / 8;
  const auto old = image.at(kHeader + at);
  const auto bit = static_cast<std::uint8_t>(0x80 >> (data_sector % 8));

  // Sector 4 is the map; this marks the first file's first data sector free in that map.
  edit.write(at, Bytes{static_cast<std::uint8_t>(old | bit)});
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
  CHECK(repaired.left.sound());
  CHECK(repaired.left.volumes[0].faults.empty());
  const auto now = media::open_medium(repaired.image, disk.name);
  const auto& files = *now.volumes[0].files;
  const auto old_disk = disk.open();
  for (const auto& name : disk.files) {
    INFO(name);
    const auto before = media::find_file(*old_disk.volumes[0].files, name);
    const auto after = media::find_file(files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(files.read(*after).bytes == old_disk.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: TI-99 DOS repairs a sector marked free", "[media][check]") {
  const auto disk = disk_of("ti99");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kFirstDataMap = 56 + 34 / 8; // sector 34 is the first file's first data sector
  constexpr std::uint8_t kSector34 = 1u << (34 & 7);
  edit.write(kFirstDataMap,
             Bytes{static_cast<std::uint8_t>(disk.image.at(static_cast<std::size_t>(kFirstDataMap)) & ~kSector34)});
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: double-sided TI-99 DOS repairs a sector marked free", "[media][check]") {
  const auto disk = disk_of("ti99-ds");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kFirstDataMap = 56 + 34 / 8; // sector 34 is the first file's first data sector
  constexpr std::uint8_t kSector34 = 1u << (34 & 7);
  edit.write(kFirstDataMap,
             Bytes{static_cast<std::uint8_t>(disk.image.at(static_cast<std::size_t>(kFirstDataMap)) & ~kSector34)});
  const auto broken = media::open_medium(edit.image(), disk.name);
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  REQUIRE(found.can_repair());

  const auto repaired = media::repair_medium(broken);
  INFO(all_of(repaired.left));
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

TEST_CASE("Media check: Adam EOS free room is found and put right", "[media][check]") {
  const auto disk = disk_of("adam");
  media::ImageEdit edit(disk.open());
  constexpr std::string_view kLeft = "BLOCKS LEFT";
  const auto left = std::ranges::search(disk.image, kLeft).begin() - disk.image.begin();
  edit.write(static_cast<std::uint64_t>(left) + 17, Bytes{1, 0});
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
    const auto before = media::find_file(*old.volumes[0].files, name);
    const auto after = media::find_file(files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(files.read(*after).bytes == old.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: Adam EOS data-pack free room is found and put right", "[media][check]") {
  const auto disk = disk_of("adam-ddp");
  media::ImageEdit edit(disk.open());
  constexpr std::string_view kLeft = "BLOCKS LEFT";
  const auto left = std::ranges::search(disk.image, kLeft).begin() - disk.image.begin();
  edit.write(static_cast<std::uint64_t>(left) + 17, Bytes{1, 0});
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
    const auto before = media::find_file(*old.volumes[0].files, name);
    const auto after = media::find_file(files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(files.read(*after).bytes == old.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: UCSD p-System file count is found and put right", "[media][check]") {
  const auto disk = disk_of("ucsd");
  media::ImageEdit edit(disk.open());
  constexpr std::uint64_t kFileCount = 2 * 512 + 16; // directory entry zero at block 2, file count is offset 16
  edit.write(kFileCount, Bytes{2, 0});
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
    const auto before = media::find_file(*old.volumes[0].files, name);
    const auto after = media::find_file(files, name);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(files.read(*after).bytes == old.volumes[0].files->read(*before).bytes);
  }
}

TEST_CASE("Media check: North Star DOS reports a past-end run and is read only", "[media][check]") {
  const auto* blank = media::find_blank("northstar");
  REQUIRE(blank != nullptr);
  Bytes image = media::make_blank(*blank, {});

  auto put_word = [&](std::size_t at, std::uint16_t value) {
    image.at(at) = static_cast<std::uint8_t>(value);
    image.at(at + 1) = static_cast<std::uint8_t>(value >> 8);
  };
  for (std::size_t i = 0; i < 4; ++i) {
    image.at(16 + i) = static_cast<std::uint8_t>("DATA"[i]);
  }
  for (std::size_t i = 4; i < 8; ++i) {
    image.at(16 + i) = ' ';
  }
  put_word(16 + 8, 10);
  put_word(16 + 10, 2);
  image.at(16 + 12) = 0x81;

  const auto clean = media::check_medium(media::open_medium(image, "disk.nsi"));
  CHECK(clean.sound());
  CHECK_FALSE(clean.can_repair());

  put_word(16 + 8, 348);
  put_word(16 + 10, 349);
  const auto damaged = media::check_medium(media::open_medium(image, "disk.nsi"));
  CHECK_FALSE(damaged.sound());
  CHECK_FALSE(damaged.can_repair());
}

TEST_CASE("Media check: VZ DOS files and a chain loop are checked", "[media][check]") {
  constexpr std::size_t kTrack = 16 * 128;
  constexpr std::size_t kSector = 128;
  constexpr std::size_t kDisk = 40 * kTrack;
  Bytes image(kDisk, 0);
  image[0] = 'T';
  image[1] = ':';
  std::ranges::copy(std::string_view{"HELLO   "}, image.begin() + 2);
  image[10] = 1;
  image[11] = 1;
  image[12] = 0;
  image[13] = 0;
  image[14] = 0x2C;
  image[15] = 1;

  const auto sector = [&](std::size_t track, std::size_t number) { return track * kTrack + number * kSector; };
  std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(sector(1, 1)), 126, std::uint8_t{0x11});
  image[sector(1, 1) + 126] = 1;
  image[sector(1, 1) + 127] = 2;
  std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(sector(1, 2)), 126, std::uint8_t{0x22});
  image[sector(1, 2) + 126] = 2;
  image[sector(1, 2) + 127] = 1;
  std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(sector(2, 1)), 48, std::uint8_t{0x33});

  for (const std::size_t n : {1, 2, 17}) { // the map starts with track 1
    image[15 * kSector + n / 8] |= static_cast<std::uint8_t>(1u << (n % 8));
  }

  const media::Medium sound = media::open_medium(image, "disk.dsk");
  REQUIRE_FALSE(sound.volumes.empty());
  const auto clean = media::check_medium(sound);
  INFO(all_of(clean));
  CHECK(clean.volumes[0].faults.empty());
  CHECK_FALSE(clean.can_repair());

  image[sector(1, 1) + 126] = 1;
  image[sector(1, 1) + 127] = 1;
  const media::Medium broken = media::open_medium(image, "disk.dsk");
  const auto found = media::check_medium(broken);
  INFO(all_of(found));
  CHECK_FALSE(found.volumes[0].faults.empty());
  CHECK_FALSE(found.can_repair());
}

TEST_CASE("Media check: PFS3 is checked without a repair", "[media][check]") {
  constexpr std::uint64_t kSector = 512;
  constexpr std::size_t kRoot = 2;
  constexpr std::size_t kIndex = 14;
  constexpr std::size_t kAnodes = 16;
  constexpr std::size_t kDirectory = 20;

  auto make = [&]() {
    Bytes image(1000 * kSector);
    const auto put = [&](std::size_t at, std::string_view text) {
      std::copy(text.begin(), text.end(), image.begin() + static_cast<std::ptrdiff_t>(at));
    };
    const auto put16 = [&](std::size_t at, std::uint16_t value) {
      image[at] = static_cast<std::uint8_t>(value >> 8);
      image[at + 1] = static_cast<std::uint8_t>(value);
    };
    const auto put32 = [&](std::size_t at, std::uint32_t value) {
      put16(at, static_cast<std::uint16_t>(value >> 16));
      put16(at + 2, static_cast<std::uint16_t>(value));
    };

    put(kRoot * kSector, "PFS\1");
    put32(kRoot * kSector + 4, 0);
    image[kRoot * kSector + 20] = 4;
    put(kRoot * kSector + 21, "Work");
    put32(kRoot * kSector + 52, 99);
    put32(kRoot * kSector + 56, 2);
    put16(kRoot * kSector + 64, 1024);
    put32(kRoot * kSector + 68, 950);
    put32(kRoot * kSector + 72, 50);
    put32(kRoot * kSector + 84, 1000);
    put32(kRoot * kSector + 116, kIndex);

    put(kIndex * kSector, "IB");
    put32(kIndex * kSector + 12, kAnodes);
    put(kAnodes * kSector, "AB");
    put32(kAnodes * kSector + 16 + 12 * 5, 1);
    put32(kAnodes * kSector + 16 + 12 * 5 + 4, kDirectory);
    put32(kAnodes * kSector + 16 + 12 * 5 + 8, 0);
    put32(kAnodes * kSector + 16 + 12 * 6, 1);
    put32(kAnodes * kSector + 16 + 12 * 6 + 4, 500);
    put32(kAnodes * kSector + 16 + 12 * 6 + 8, 7);
    put32(kAnodes * kSector + 16 + 12 * 7, 1);
    put32(kAnodes * kSector + 16 + 12 * 7 + 4, 300);
    put32(kAnodes * kSector + 16 + 12 * 7 + 8, 0);

    put(kDirectory * kSector, "DB");
    const std::size_t at = kDirectory * kSector + 20;
    image[at] = 27;
    image[at + 1] = static_cast<std::uint8_t>(-3);
    put32(at + 2, 6);
    put32(at + 6, 700);
    image[at + 16] = 0;
    image[at + 17] = 3;
    put(at + 18, "One");
    image[at + 21] = 0;
    return image;
  };

  const auto sound = make();
  const auto sound_medium = media::open_medium(sound, "disk.hdf");
  const auto sound_report = media::check_medium(sound_medium);
  CHECK(sound_report.volumes[0].faults.empty());
  CHECK_FALSE(sound_report.can_repair());

  auto broken = make();
  const std::size_t loop = kAnodes * kSector + 16 + 12 * 6 + 8;
  broken[loop] = 0;
  broken[loop + 1] = 0;
  broken[loop + 2] = 0;
  broken[loop + 3] = 6;
  const auto broken_medium = media::open_medium(broken, "disk.hdf");
  const auto broken_report = media::check_medium(broken_medium);
  CHECK_FALSE(broken_report.volumes[0].faults.empty());
  CHECK_FALSE(broken_report.can_repair());
}

namespace {

void put(Bytes& image, std::size_t at, std::string_view text) {
  std::ranges::copy(text, image.begin() + static_cast<std::ptrdiff_t>(at));
}
void put(Bytes& image, std::size_t at, std::initializer_list<std::uint8_t> bytes) {
  std::ranges::copy(bytes, image.begin() + static_cast<std::ptrdiff_t>(at));
}

// What a check says of an image that must be known to have a filing system.
media::CheckReport checked(const Bytes& image, const std::string& name, std::string_view system) {
  auto report = media::check_medium(media::open_medium(image, name));
  REQUIRE_FALSE(report.volumes.empty());
  REQUIRE(report.volumes[0].system == system);
  CHECK(report.volumes[0].looked);
  CHECK_FALSE(report.can_repair()); // these are only read
  return report;
}

} // namespace

TEST_CASE("Media check: TRSDOS: a file's granule that the map has as free", "[media][check]") {
  constexpr std::size_t kTrack = 10 * 256;
  constexpr std::size_t kDirectory = 17 * kTrack;
  Bytes image(35 * kTrack, 0);
  image[2] = 17;
  image[kDirectory] = 1; // the boot granule
  image[kDirectory + 3] = 1;
  image[kDirectory + 17] = 3;
  std::fill_n(image.begin() + kDirectory + 256, 16, std::uint8_t{0x55}); // the names' hashes
  const std::size_t boot = kDirectory + 2 * 256;
  put(image, boot, {0x5D});
  put(image, boot + 5, "BOOT    SYS");
  put(image, boot + 20, {5, 0, 0, 0, 0xFF, 0xFF});
  const std::size_t file = kDirectory + 4 * 256;
  put(image, file, {0x10});
  put(image, file + 5, "PROGRAM CMD");
  put(image, file + 20, {5, 0, 3, 0, 0xFF, 0xFF}); // five sectors: cylinder 3, from its first granule, one
  {
    const auto report = checked(image, "disk.dsk", "TRSDOS");
    INFO(all_of(report));
    CHECK(report.sound());
  }
  image[kDirectory + 3] = 0;
  const auto report = checked(image, "disk.dsk", "TRSDOS");
  INFO(all_of(report));
  CHECK_FALSE(report.sound());
}

TEST_CASE("Media check: HP LIF: two files in the same sectors", "[media][check]") {
  constexpr std::size_t kDirectory = 2 * 256;
  Bytes image(100 * 256, 0);
  put(image, 0, {0x80, 0});
  put(image, 2, "TEST  ");
  put(image, 11, {2, 0x10, 0});
  put(image, 19, {1});
  const auto entry = [&](std::size_t number, std::string_view name, std::uint8_t first) {
    const std::size_t at = kDirectory + number * 32;
    put(image, at, name);
    put(image, at + 10, {0, 1, 0, 0, 0, first, 0, 0, 0, 4});
    put(image, at + 26, {0x80, 1});
  };
  entry(0, "FIRST     ", 10);
  entry(1, "SECOND    ", 14);
  put(image, kDirectory + 2 * 32 + 10, {0xFF, 0xFF});
  CHECK(checked(image, "disk.lif", "HP LIF").sound());
  entry(1, "SECOND    ", 13);
  const auto report = checked(image, "disk.lif", "HP LIF");
  INFO(all_of(report));
  CHECK_FALSE(report.sound());
}

TEST_CASE("Media check: Sedoric: a file's chain, and the map", "[media][check]") {
  const auto sector = [](std::size_t track, std::size_t number) { return (track * 17 + number - 1) * 256; };
  Bytes image(42 * 17 * 256, 0);
  put(image, sector(20, 1) + 9, "TEST                 ");
  put(image, sector(20, 2), {0xFF, 0, 0, 0, 1, 0, 42, 17, 1, 42});
  std::fill(image.begin() + static_cast<std::ptrdiff_t>(sector(20, 2)) + 16,
            image.begin() + static_cast<std::ptrdiff_t>(sector(20, 3)), std::uint8_t{0xFF});
  const auto use = [&](std::size_t track, std::size_t number) {
    const std::size_t bit = track * 17 + number - 1;
    image[sector(20, 2) + 16 + bit / 8] &= static_cast<std::uint8_t>(~(1U << (bit % 8)));
  };
  for (const std::size_t number : {1, 2, 3, 4}) {
    use(20, number);
  }
  put(image, sector(20, 4) + 16, "HELLO    BAS");
  put(image, sector(20, 4) + 28, {21, 1, 3, 0x40});
  put(image, sector(21, 1),
      {0, 0, 0xFF, 0x80, 1, 5, 0, 7, 0, 0, 2, 0, 30, 2, 30, 3}); // its descriptor, and two sectors
  use(21, 1);
  use(30, 2);
  use(30, 3);
  {
    const auto report = checked(image, "a.dsk", "Sedoric");
    INFO(all_of(report));
    CHECK(report.sound());
  }
  auto free = image;
  free[sector(20, 2) + 16 + (30 * 17 + 1) / 8] = 0xFF;
  CHECK_FALSE(checked(free, "a.dsk", "Sedoric").sound());
  auto twice = image;
  put(twice, sector(21, 1) + 14, {30, 2});
  CHECK_FALSE(checked(twice, "a.dsk", "Sedoric").sound());
  auto off = image;
  put(off, sector(21, 1) + 14, {90, 2});
  CHECK_FALSE(checked(off, "a.dsk", "Sedoric").sound());
}
