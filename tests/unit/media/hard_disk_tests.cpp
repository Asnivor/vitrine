// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Hard disks divided and formatted, and one partition formatted anew.

#include "media/check/check.h"
#include "media/create/blank.h"
#include "media/create/hard_disk.h"
#include "media/edit/edit.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace media = vitrine::media;
using media::DiskSystem;

namespace {

// A large image of which only the pieces are in memory.
class SparseSource : public media::Source {
public:
  explicit SparseSource(media::SparseImage image) : image_(std::move(image)) {}
  [[nodiscard]] std::uint64_t size() const override { return image_.size; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    std::ranges::fill(out, std::uint8_t{0});
    for (const auto& [at, bytes] : image_.pieces) {
      const auto from = std::max(at, offset), to = std::min(at + bytes.size(), offset + out.size());
      if (from < to) {
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(from - at), to - from,
                    out.begin() + static_cast<std::ptrdiff_t>(from - offset));
      }
    }
    return offset + out.size() <= image_.size;
  }

private:
  media::SparseImage image_;
};

} // namespace

TEST_CASE("Media hard disk: a PC's, with its partitions", "[media][hard-disk]") {
  const auto parts = media::parse_partitions("20:DOS, 10:WORK:fat12 rest:GAMES");
  REQUIRE(parts.size() == 3);
  CHECK(parts[1].system == DiskSystem::Fat12);
  CHECK(parts[2].megabytes == 0);
  const auto m = media::open_medium(media::pc_hard_disk({60, parts, 7}).whole(), "disk.img");
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == "mbr");
  REQUIRE(m.volumes.size() == 3);
  for (std::size_t i = 0; i < 3; ++i) {
    INFO(i);
    REQUIRE(m.volumes[i].files != nullptr);
    CHECK(m.volumes[i].files->label() == parts[i].name);
    CHECK(m.volumes[i].type == (i == 1 ? "FAT12" : "FAT16"));
  }
  CHECK(media::check_medium(m).sound());
  // files go on each and come back
  media::ImageEdit edit(m);
  const std::vector<std::uint8_t> data(70000, 0x42);
  for (std::size_t i = 0; i < 3; ++i) {
    (void)edit.add(i, "", {"BIG.DAT", data, {}, {}});
  }
  const auto again = media::open_medium(edit.image(), "disk.img");
  for (const auto& v : again.volumes) {
    const auto file = media::find_file(*v.files, "BIG.DAT");
    REQUIRE(file);
    CHECK(v.files->read(*file).bytes == data);
  }
  CHECK(media::check_medium(again).sound());
}

TEST_CASE("Media hard disk: an Amiga's, with its partitions", "[media][hard-disk]") {
  const auto m = media::open_medium(
      media::amiga_hard_disk({40, media::parse_partitions("10:Workbench rest:Old:ofs"), 1}).whole(), "a.hdf");
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == "rdb");
  REQUIRE(m.volumes.size() == 2);
  REQUIRE(m.volumes[0].files != nullptr);
  REQUIRE(m.volumes[1].files != nullptr);
  CHECK(m.volumes[0].files->label() == "Workbench");
  CHECK(m.volumes[1].files->label() == "Old");
  CHECK(media::check_medium(m).sound());
  media::ImageEdit edit(m);
  const std::vector<std::uint8_t> data(200000, 0x42);
  (void)edit.add(0, "", {"big", data, {}, {}});
  (void)edit.add(1, "", {"big", data, {}, {}});
  const auto again = media::open_medium(edit.image(), "a.hdf");
  CHECK(media::check_medium(again).sound());
}

TEST_CASE("Media hard disk: every filing system formats at every size it takes", "[media][hard-disk]") {
  struct Size {
    DiskSystem system;
    std::uint64_t megabytes;
    const char* name;
  };
  for (const auto& [system, megabytes, name] :
       {Size{DiskSystem::Fat, 5, "FAT12"}, Size{DiskSystem::Fat, 20, "FAT16"}, Size{DiskSystem::Fat, 504, "FAT16"},
        Size{DiskSystem::Fat, 2000, "FAT16"}, Size{DiskSystem::Fat, 8000, "FAT32"},
        Size{DiskSystem::Fat32, 300, "FAT32"}, Size{DiskSystem::Fat, 100000, "FAT32"}}) {
    INFO(name << ", " << megabytes << " MB");
    const auto source = std::make_shared<SparseSource>(media::format_volume(system, megabytes << 20, {"NAME"}));
    const auto files = media::open_fat(source);
    REQUIRE(files != nullptr);
    CHECK(files->name().starts_with(name));
    CHECK(files->label() == "NAME");
    CHECK(files->list().empty());
    CHECK(files->free_bytes().value_or(0) > (megabytes << 20) / 100 * 98);
  }
  for (const auto megabytes :
       std::initializer_list<std::uint64_t>{5, 60, 500, 4000}) { // the largest needs its map listed outside the root
    INFO("AmigaDOS, " << megabytes << " MB");
    const auto source =
        std::make_shared<SparseSource>(media::format_volume(DiskSystem::AmigaFfs, megabytes << 20, {"Name"}));
    const auto files = media::open_amiga_dos(source);
    REQUIRE(files != nullptr);
    CHECK(files->label() == "Name");
    CHECK(files->free_bytes().value_or(0) > (megabytes << 20) / 100 * 98);
  }
  CHECK_THROWS_AS(media::format_volume(DiskSystem::Fat32, 10u << 20, {}), std::runtime_error);
  CHECK_THROWS_AS(media::format_volume(DiskSystem::Fat12, std::uint64_t{4} << 30, {}), std::runtime_error);
}

TEST_CASE("Media hard disk: a sparse 100 MB FAT image keeps only its changed blocks", "[media][hard-disk][edit]") {
  constexpr std::uint64_t kMegabytes = 100;
  const auto sparse = media::format_volume(DiskSystem::Fat16, kMegabytes << 20, {"SPARSE"});
  const auto whole = sparse.whole();
  auto formatted = media::open_medium(whole, "disk.img");
  REQUIRE(formatted.format() != nullptr);
  REQUIRE(formatted.volumes.size() == 1);
  REQUIRE(formatted.volumes[0].files != nullptr);

  const auto source = std::make_shared<SparseSource>(sparse);
  auto large = media::reopen(formatted, source);
  large.data = nullptr;
  media::ImageEdit edit(large);

  (void)edit.add(0, "", {"KEEP.TXT", {1, 2, 3, 4}, {}, {}});
  (void)edit.add(0, "", {"DELETE.TXT", {5, 6, 7}, {}, {}});
  edit.remove(0, "DELETE.TXT");

  const auto result = media::open_medium(edit.image(), "disk.img");
  REQUIRE(result.volumes.size() == 1);
  REQUIRE(result.volumes[0].files != nullptr);
  CHECK(media::find_file(*result.volumes[0].files, "DELETE.TXT") == std::nullopt);
  const auto kept = media::find_file(*result.volumes[0].files, "KEEP.TXT");
  REQUIRE(kept);
  CHECK(result.volumes[0].files->read(*kept).bytes == std::vector<std::uint8_t>{1, 2, 3, 4});
  CHECK(edit.changed_units().size() < 1000);
}

TEST_CASE("Media hard disk: what doesn't go is refused", "[media][hard-disk]") {
  CHECK_THROWS_AS(media::pc_hard_disk({20, media::parse_partitions("15 15"), 1}), std::runtime_error);
  CHECK_THROWS_AS(media::pc_hard_disk({20, media::parse_partitions("rest rest rest rest rest"), 1}),
                  std::runtime_error);
  CHECK_THROWS_AS(media::pc_hard_disk({20, media::parse_partitions("rest:X:ffs"), 1}), std::runtime_error);
  CHECK_THROWS_AS(media::amiga_hard_disk({20, media::parse_partitions("rest:X:fat16"), 1}), std::runtime_error);
  CHECK_THROWS_AS(media::amiga_hard_disk({5000, media::parse_partitions("rest"), 1}), std::runtime_error);
  CHECK_THROWS_AS(media::parse_partitions("ten"), std::invalid_argument);
  CHECK_THROWS_AS(media::parse_partitions("10:A:ntfs"), std::invalid_argument);
  CHECK(media::parse_partitions("  ").empty());
}

TEST_CASE("Media hard disk: one partition is formatted and the others are left alone", "[media][hard-disk]") {
  struct Kind {
    const char *blank, *name, *parts;
  };
  for (const auto& [blank, name, parts] :
       {Kind{"pc-hard-disk", "a.img", "10:ONE rest:TWO"}, Kind{"amiga-hard-disk", "a.hdf", "10:One:ofs rest:Two"}}) {
    INFO(blank);
    const auto partitions = media::parse_partitions(parts);
    media::BlankOptions options;
    options.partitions = partitions;
    media::ImageEdit edit(media::open_medium(media::make_blank(*media::find_blank(blank), options), name));
    (void)edit.add(0, "", {"first", {1, 2, 3}, {}, {}});
    (void)edit.add(1, "", {"second", {4, 5, 6}, {}, {}});
    const auto before = edit.image();
    REQUIRE(edit.formats_as(1));
    edit.format_volume(1, "New", 5);
    CHECK(edit.undo_name() == "Format");
    const auto m = media::open_medium(edit.image(), name);
    REQUIRE(m.volumes.size() == 2);
    CHECK(m.volumes[0].files->list().size() == 1);
    CHECK(m.volumes[1].files->list().empty());
    CHECK(media::upper(m.volumes[1].files->label()) == "NEW");
    CHECK(media::check_medium(m).sound());
    edit.undo();
    CHECK(edit.image() == before);
  }
}

TEST_CASE("Media hard disk: partitions can be taken off and added in the free space", "[media][hard-disk]") {
  const auto image = media::pc_hard_disk({100, media::parse_partitions("20:ONE 20:TWO rest:THREE"), 7}).whole();
  auto before = media::open_medium(image, "disk.img");
  REQUIRE(before.format() != nullptr);
  REQUIRE(before.volumes.size() == 3);
  const std::vector<std::uint8_t> boot(image.begin(), image.begin() + 446);
  const auto one_offset = before.volumes[0].offset;
  const auto three_offset = before.volumes[2].offset;

  media::ImageEdit edit(before);
  edit.remove_partition(1);
  const auto removed = media::open_medium(edit.image(), "disk.img");
  REQUIRE(removed.volumes.size() == 2);
  CHECK(removed.volumes[0].offset == one_offset);
  CHECK(removed.volumes[1].offset == three_offset);

  edit.add_partition({20, "FOUR", DiskSystem::Fat16});
  const auto added = media::open_medium(edit.image(), "disk.img");
  REQUIRE(added.volumes.size() == 3);
  CHECK(added.volumes[0].offset == one_offset);
  CHECK(added.volumes[2].offset == three_offset);
  REQUIRE(added.volumes[1].files != nullptr);
  CHECK(added.volumes[1].files->label() == "FOUR");
  CHECK(added.volumes[1].type == "FAT16");
  CHECK(media::check_medium(added).sound());

  const auto result = edit.image();
  CHECK(std::vector<std::uint8_t>(result.begin(), result.begin() + 446) == boot);
  CHECK(result[510] == 0x55);
  CHECK(result[511] == 0xAA);
}
