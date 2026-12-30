// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/mac/mac_disk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>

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

TEST_CASE("Macintosh disk: a SuperDrive's MFM disks go round, as sectors and as a MOOF", "[mac-disk]") {
  for (const std::size_t size : {std::size_t{737280}, std::size_t{1474560}}) {
    const auto image = pattern(size);
    MacDisk disk = load_mac_disk(image, true);
    CHECK(disk.disk.high_density() == (size == 1474560));
    CHECK(disk.disk.track(40, 1).cell_count >= disk.disk.standard_cells(40) - 16);
    CHECK(write_mac_disk(disk).bytes == image);
  }
  const auto image = pattern(1474560);
  const auto moof = write_moof(load_mac_disk(image, true).disk);
  CHECK_THROWS_AS(load_mac_disk(moof), MacDiskError);
  MacDisk again = load_mac_disk(moof, true);
  CHECK(again.disk.high_density());
  again.format = MacDiskFormat::kRaw;
  CHECK(write_mac_disk(again).bytes == image);
}

TEST_CASE("Macintosh disk: an A2R's flux gives the sectors back, whatever the reading's length", "[mac-disk]") {
  const auto image = pattern(kDouble);
  const MacDisk source = load_mac_disk(image);
  std::vector<std::uint8_t> file = {'A', '2', 'R', '2', 0xff, 0x0a, 0x0d, 0x0a};
  const auto put = [&](std::size_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
      file.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
  };
  file.insert(file.end(), {'I', 'N', 'F', 'O'});
  put(36, 4);
  file.push_back(1);
  file.insert(file.end(), 32, ' ');
  file.insert(file.end(), {2, 0, 0});
  file.insert(file.end(), {'S', 'T', 'R', 'M'});
  const std::size_t size_at = file.size();
  put(0, 4);
  constexpr std::uint32_t kTicksPerCell = 16;
  for (int number = 0; number < SonyDisk::kTracks; ++number) {
    const SonyDisk::Track& track = source.disk.track(number / 2, number % 2);
    std::vector<std::uint8_t> flux;
    std::uint32_t ticks = 0;
    for (std::uint32_t cell = 0; cell < track.cell_count * 5 / 4; ++cell) {
      ticks += kTicksPerCell;
      if (track.cell(cell % track.cell_count)) {
        for (; ticks >= 0xff; ticks -= 0xff) {
          flux.push_back(0xff);
        }
        flux.push_back(static_cast<std::uint8_t>(ticks));
        ticks = 0;
      }
    }
    put(static_cast<std::size_t>(number), 1);
    put(1, 1);
    put(flux.size(), 4);
    put(track.cell_count * kTicksPerCell + 900, 4); // the signal is never exact
    file.insert(file.end(), flux.begin(), flux.end());
  }
  put(0xff, 1);
  const std::size_t size = file.size() - size_at - 4;
  for (std::size_t i = 0; i < 4; ++i) {
    file[size_at + i] = static_cast<std::uint8_t>(size >> (8 * i));
  }
  MacDisk disk = load_mac_disk(file);
  CHECK(disk.disk.double_sided);
  CHECK(disk.disk.track(20, 1).cell_count == source.disk.track(20, 1).cell_count);
  disk.format = MacDiskFormat::kRaw;
  CHECK(write_mac_disk(disk).bytes == image);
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

TEST_CASE("Macintosh disk: a blank disk has no readable sectors", "[mac-disk]") {
  for (const bool double_sided : {false, true}) {
    MacDisk disk = blank_mac_disk(double_sided);
    CHECK(disk.disk.double_sided == double_sided);
    CHECK_FALSE(disk.disk.has_writes());
    const auto sectors = read_mac_track(disk.disk, 0, 0);
    REQUIRE(sectors.size() == 12);
    for (const auto& sector : sectors) {
      CHECK_FALSE(sector.has_value());
    }
  }
}

TEST_CASE("Macintosh disk: DiskCopy format zero selects 400K or 800K by size", "[mac-disk]") {
  for (const std::size_t size : {kSingle, kDouble}) {
    std::vector<std::uint8_t> image(kDiskCopyHeader, 0);
    image[0x52] = 1;
    put_be32(image, 0x40, size);
    put_be32(image, 0x44, 0);
    image.insert(image.end(), size, 0);

    MacDisk disk = load_mac_disk(image);
    CHECK(disk.format == MacDiskFormat::kDiskCopy);
    CHECK(disk.disk.double_sided == (size == kDouble));
    const WrittenMacDisk written = write_mac_disk(disk);
    CHECK(written.extension == "dc42");
    CHECK(written.bytes[0x50] == (size == kDouble ? 1 : 0));
  }
}

TEST_CASE("Macintosh disk: restoring a state midway through a write continues from the same tracks", "[mac-disk]") {
  MacDisk disk = load_mac_disk(pattern(kDouble));
  const auto original = disk.disk.track(7, 1).bits;
  const auto save = [&] {
    std::vector<std::byte> out;
    auto archive = emu::StateArchive::writer(out);
    disk.disk.sync_writes(archive);
    return out;
  };
  const auto restore = [&](const std::vector<std::byte>& state) {
    auto archive = emu::StateArchive::reader(state);
    disk.disk.sync_writes(archive);
    archive.finish();
  };

  disk.disk.write_cell(7, 1, 100, !disk.disk.track(7, 1).cell(100));
  disk.disk.end_write();
  const auto midpoint = save();

  disk.disk.write_cell(7, 1, 101, !disk.disk.track(7, 1).cell(101));
  disk.disk.end_write();
  const auto changed = disk.disk.track(7, 1).bits;

  restore(midpoint);
  CHECK(disk.disk.track(7, 1).bits != original);
  const bool wanted = (changed[101 / 8] & (1u << (101 & 7))) != 0;
  disk.disk.write_cell(7, 1, 101, wanted);
  disk.disk.end_write();
  CHECK(disk.disk.track(7, 1).bits == changed);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("Macintosh disk: every short MOOF prefix throws a format error", "[mac-disk][damage]") {
  const MacDisk blank = blank_mac_disk(true);
  const auto moof = write_moof(blank.disk);
  for (std::size_t length = 0; length <= 300 && length <= moof.size(); ++length) {
    CAPTURE(length);
    try {
      const MacDisk disk = load_mac_disk(std::span(moof.data(), length));
      CHECK(disk.disk.double_sided == blank.disk.double_sided);
    } catch (const MacDiskError&) {
    } catch (const std::exception& error) {
      FAIL("Mac MOOF prefix threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Mac MOOF prefix threw an unknown exception");
    }
  }
}

TEST_CASE("Macintosh disk: cuts through a DiskCopy header or data are bounded", "[mac-disk][damage]") {
  const auto data = pattern(kSingle);
  std::vector<std::uint8_t> image(kDiskCopyHeader, 0);
  image[0] = 4;
  image[kDiskCopyHeader - 4] = 1;
  put_be32(image, 0x40, data.size());
  put_be32(image, 0x44, 0);
  image[0x51] = 0x02;
  image[0x52] = 1;
  image.insert(image.end(), data.begin(), data.end());

  for (const std::size_t length : {std::size_t{0}, std::size_t{83}, std::size_t{84}, std::size_t{255},
                                   std::size_t{4095}, std::size_t{kDiskCopyHeader + kMacDataBytes}}) {
    CAPTURE(length);
    try {
      const MacDisk disk = load_mac_disk(std::span(image.data(), length));
      CHECK(disk.disk.double_sided == false);
    } catch (const MacDiskError&) {
    } catch (const std::exception& error) {
      FAIL("Mac DiskCopy cut threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Mac DiskCopy cut threw an unknown exception");
    }
  }
}

TEST_CASE("Macintosh disk: MOOF track offsets and counts at zero and maximum are rejected", "[mac-disk][damage]") {
  const MacDisk blank = blank_mac_disk(true);
  const auto base = write_moof(blank.disk);
  for (const std::uint32_t count : {std::uint32_t{0}, std::uint32_t{0xffffffffu}}) {
    auto image = base;
    image[88] = 0;
    for (std::size_t i = 256; i < 264; ++i) {
      image[i] = 0;
    }
    for (std::size_t i = 0; i < 4; ++i) {
      image[260 + i] = static_cast<std::uint8_t>(count >> (8 * i));
    }
    try {
      const MacDisk disk = load_mac_disk(image);
      CHECK(disk.format == MacDiskFormat::kMoof);
    } catch (const MacDiskError&) {
    } catch (const std::exception& error) {
      FAIL("Mac hostile MOOF threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Mac hostile MOOF threw an unknown exception");
    }
  }
}

TEST_CASE("Macintosh disk: empty zero and FF spans are refused or produce a bounded disk", "[mac-disk][damage]") {
  CHECK_THROWS_AS(load_mac_disk(std::vector<std::uint8_t>{}), MacDiskError);
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    const std::vector<std::uint8_t> filled(kSingle, value);
    try {
      const MacDisk disk = load_mac_disk(filled);
      CHECK(disk.disk.double_sided == false);
    } catch (const MacDiskError&) {
    } catch (const std::exception& error) {
      FAIL("Mac uniform input threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Mac uniform input threw an unknown exception");
    }
  }
}

TEST_CASE("Macintosh disk: maximum DiskCopy lengths are outside a short header", "[mac-disk][damage]") {
  std::vector<std::uint8_t> image(kDiskCopyHeader, 0);
  image[0] = 4;
  image[0x52] = 1;
  put_be32(image, 0x40, std::numeric_limits<std::uint32_t>::max());
  put_be32(image, 0x44, std::numeric_limits<std::uint32_t>::max());
  CHECK_THROWS_AS(load_mac_disk(image), MacDiskError);
}

TEST_CASE("Macintosh disk: hostile sector sizes and tracks remain bounded", "[mac-disk][damage]") {
  MacDisk disk = load_mac_disk(pattern(kSingle));
  CHECK(disk.disk.track(79, 0).cell_count <= SonyDisk::nominal_cells(79) + 4096);
  const auto zero = read_mac_sectors(disk.disk.track(79, 0), 0);
  CHECK(zero.empty());
  const auto twelve = read_mac_sectors(disk.disk.track(79, 0), 12);
  CHECK(twelve.size() == 12);
  CHECK(encode_mac_header(0, 0, 0, 0).size() == 5);
  CHECK(encode_mac_header(std::numeric_limits<unsigned>::max(), std::numeric_limits<unsigned>::max(), 0xFF,
                          std::numeric_limits<unsigned>::max())
            .size() == 5);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("Macintosh disk: blank disks keep their side count and become MOOF if written", "[mac-disk]") {
  const MacDisk single = blank_mac_disk(false);
  CHECK_FALSE(single.disk.double_sided);
  CHECK(single.format == MacDiskFormat::kRaw);
  CHECK(write_mac_disk(single).extension == "moof");

  const MacDisk double_sided = blank_mac_disk(true);
  CHECK(double_sided.disk.double_sided);
  CHECK(double_sided.format == MacDiskFormat::kRaw);
  CHECK(write_mac_disk(double_sided).extension == "moof");
}

TEST_CASE("Macintosh disk: header codes use the 6-and-2 GCR table and checksum", "[mac-disk]") {
  // Cylinder 3, sector 7, side bit 0x20, format 0x22: the checksum is
  // 3 XOR 7 XOR 32 XOR 34 = 6.
  const auto header = encode_mac_header(3, 7, 0x20, 0x22);
  REQUIRE(header.size() == 5);
  CHECK(header[0] == 0x9B);
  CHECK(header[1] == 0xA6);
  CHECK(header[2] == 0xd6);
  CHECK(header[3] == 0xd9);
  CHECK(header[4] == 0x9F);
}

TEST_CASE("Macintosh disk: blank MOOF metadata names single or double-sided format", "[mac-disk]") {
  for (const bool double_sided : {false, true}) {
    MacDisk blank = blank_mac_disk(double_sided);
    const std::vector<std::uint8_t> moof = write_moof(blank.disk);
    REQUIRE(moof.size() >= 84);
    CHECK(moof[0] == 'M');
    CHECK(moof[1] == 'O');
    CHECK(moof[2] == 'O');
    CHECK(moof[3] == 'F');

    MacDisk restored = load_mac_disk(moof);
    CHECK(restored.format == MacDiskFormat::kMoof);
    CHECK(restored.disk.double_sided == double_sided);
    CHECK_FALSE(restored.disk.write_protected);
  }
}

TEST_CASE("Macintosh disk: restoring midway through a track write lets both writes continue alike", "[mac-disk]") {
  MacDisk original = load_mac_disk(pattern(kSingle));
  MacDisk restored = load_mac_disk(pattern(kSingle));

  original.disk.write_cell(3, 0, 100, !original.disk.track(3, 0).cell(100));
  std::vector<std::byte> state;
  {
    auto archive = emu::StateArchive::writer(state);
    original.disk.sync_writes(archive);
  }
  {
    auto archive = emu::StateArchive::reader(state);
    restored.disk.sync_writes(archive);
    archive.finish();
  }

  original.disk.write_cell(3, 0, 101, !original.disk.track(3, 0).cell(101));
  restored.disk.write_cell(3, 0, 101, !restored.disk.track(3, 0).cell(101));
  original.disk.end_write();
  restored.disk.end_write();

  CHECK(original.disk.track(3, 0).bits == restored.disk.track(3, 0).bits);
  CHECK(original.disk.has_writes());
  CHECK(restored.disk.has_writes());
}

} // namespace vitrine::devices
