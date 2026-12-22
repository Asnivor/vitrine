// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/mac/mac_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSingle = 409600;
constexpr std::size_t kDouble = 819200;
constexpr std::size_t kDiskCopyHeader = 84;

std::vector<std::uint8_t> pattern(std::size_t size) {
  std::vector<std::uint8_t> data(size);
  std::uint32_t value = 0x12345678;
  for (std::uint8_t& byte : data) {
    value = value * 1664525u + 1013904223u;
    byte = static_cast<std::uint8_t>(value >> 24);
  }
  return data;
}

void put_be32(std::vector<std::uint8_t>& out, std::size_t at, std::size_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    out[at + i] = static_cast<std::uint8_t>(value >> (24 - 8 * i));
  }
}

} // namespace

TEST_CASE("Macintosh disk: a raw image's sectors survive the GCR", "[mac-disk]") {
  for (const std::size_t size : {kSingle, kDouble}) {
    const auto image = pattern(size);
    MacDisk disk = load_mac_disk(image);
    CHECK(disk.disk.double_sided == (size == kDouble));
    CHECK_FALSE(disk.disk.has_writes());
    CHECK(disk.disk.track(0, 0).cell_count == SonyDisk::nominal_cells(0));
    CHECK(disk.disk.track(79, 0).cell_count == SonyDisk::nominal_cells(79));
    const WrittenMacDisk written = write_mac_disk(disk);
    CHECK(written.extension == "dsk");
    CHECK(written.bytes == image);
  }
}

TEST_CASE("Macintosh disk: a DiskCopy image keeps its name, tags and checksums", "[mac-disk]") {
  const auto data = pattern(kSingle);
  const auto tags = pattern(kSingle / 512 * 12);
  std::vector<std::uint8_t> image(kDiskCopyHeader, 0);
  image[0] = 4;
  std::ranges::copy(std::string_view("Test"), image.begin() + 1);
  put_be32(image, 0x40, data.size());
  put_be32(image, 0x44, tags.size());
  image[0x51] = 0x02;
  image[0x52] = 1;
  image.insert(image.end(), data.begin(), data.end());
  image.insert(image.end(), tags.begin(), tags.end());

  const WrittenMacDisk first = write_mac_disk(load_mac_disk(image));
  CHECK(first.extension == "dc42");
  REQUIRE(first.bytes.size() == image.size());
  CHECK(std::equal(image.begin(), image.begin() + 0x48, first.bytes.begin()));
  CHECK(std::equal(image.begin() + kDiskCopyHeader, image.end(), first.bytes.begin() + kDiskCopyHeader));
  // and what was written is itself an image, checksums and all
  CHECK(write_mac_disk(load_mac_disk(first.bytes)).bytes == first.bytes);
}

TEST_CASE("Macintosh disk: a MOOF image goes round, and a damaged one is refused", "[mac-disk]") {
  const auto image = pattern(kDouble);
  const MacDisk disk = load_mac_disk(image);
  const auto moof = write_moof(disk.disk);
  const MacDisk again = load_mac_disk(moof);
  CHECK(again.format == MacDiskFormat::kMoof);
  CHECK(again.disk.double_sided);
  for (int cylinder : {0, 16, 40, 79}) {
    CHECK(again.disk.track(cylinder, 1).cell_count == disk.disk.track(cylinder, 1).cell_count);
    CHECK(again.disk.track(cylinder, 1).bits == disk.disk.track(cylinder, 1).bits);
  }
  auto damaged = moof;
  damaged[2000] ^= 1;
  CHECK_THROWS_AS(load_mac_disk(damaged), MacDiskError);
}

TEST_CASE("Macintosh disk: other sizes and a 1.44 MB disk are refused", "[mac-disk]") {
  CHECK_THROWS_AS(load_mac_disk(std::vector<std::uint8_t>(1000)), MacDiskError);
  CHECK_THROWS_AS(load_mac_disk(std::vector<std::uint8_t>(1474560)), MacDiskError);
}

TEST_CASE("Macintosh disk: a damaged sector makes a sector image a MOOF", "[mac-disk]") {
  MacDisk disk = load_mac_disk(pattern(kSingle));
  for (std::uint32_t cell = 3000; cell < 3400; ++cell) {
    disk.disk.write_cell(5, 0, cell, false);
  }
  disk.disk.end_write();
  CHECK(disk.disk.has_writes());
  CHECK(write_mac_disk(disk).extension == "moof");
}

TEST_CASE("Macintosh disk: a state holds the written tracks, and an older one undoes them", "[mac-disk]") {
  MacDisk disk = load_mac_disk(pattern(kSingle));
  const auto original = disk.disk.track(3, 0).bits;
  const auto save = [&] {
    std::vector<std::byte> out;
    auto archive = emu::StateArchive::writer(out);
    disk.disk.sync_writes(archive);
    return out;
  };
  const auto load = [&](const std::vector<std::byte>& state) {
    auto archive = emu::StateArchive::reader(state);
    disk.disk.sync_writes(archive);
    archive.finish();
  };
  const auto before = save();
  disk.disk.write_cell(3, 0, 100, !disk.disk.track(3, 0).cell(100));
  const auto changed = disk.disk.track(3, 0).bits;
  const auto after = save();
  CHECK(changed != original);
  load(before);
  CHECK(disk.disk.track(3, 0).bits == original);
  CHECK_FALSE(disk.disk.has_writes());
  load(after);
  CHECK(disk.disk.track(3, 0).bits == changed);
  CHECK(disk.disk.has_writes());
}

} // namespace vitrine::devices
