// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/filesystems/cpm/cpm_volume.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine::devices;

namespace {

struct CpmFormat {
  int sectors_per_track;
  int first_id;
  int reserved_tracks;
  int block_size;
  int dir_entries;
  int cylinders;
  int blocks;
};

constexpr CpmFormat kCpcData{9, 0xC1, 0, 1024, 64, 40, 180};
constexpr CpmFormat kCpcSystem{9, 0x41, 2, 1024, 64, 40, 171};
constexpr CpmFormat kIbmCpm86{8, 0x01, 1, 1024, 64, 40, 156};
constexpr CpmFormat kParaDos80{10, 0x91, 0, 2048, 128, 80, 200};

struct CpmDisk {
  FluxDisk disk;
  std::vector<std::vector<std::uint8_t>> logical;
};

TrackSector sector(int cylinder, int id, std::vector<std::uint8_t> data) {
  TrackSector out;
  out.c = static_cast<std::uint8_t>(cylinder);
  out.h = 0;
  out.r = static_cast<std::uint8_t>(id);
  out.n = 2;
  out.data = std::move(data);
  return out;
}

CpmDisk make_disk(const CpmFormat& format) {
  CpmDisk result;
  const int data_tracks = format.cylinders - format.reserved_tracks;
  result.logical.resize(static_cast<std::size_t>(data_tracks * format.sectors_per_track),
                        std::vector<std::uint8_t>(512, 0xE5));
  result.disk.declare_geometry(format.cylinders, 1);

  for (int cylinder = 0; cylinder < format.cylinders; ++cylinder) {
    std::vector<TrackSector> track;
    for (int position = 0; position < format.sectors_per_track; ++position) {
      const int id = format.first_id + position;
      std::vector<std::uint8_t> data(512, 0xE5);
      if (cylinder >= format.reserved_tracks) {
        const int logical = (cylinder - format.reserved_tracks) * format.sectors_per_track + position;
        data = result.logical.at(static_cast<std::size_t>(logical));
      }
      track.push_back(sector(cylinder, id, std::move(data)));
    }
    result.disk.set_track(cylinder, 0, mfm_format::build_standard_track(track));
  }
  return result;
}

void sync_logical(CpmDisk& result, const CpmFormat& format) {
  for (int cylinder = format.reserved_tracks; cylinder < format.cylinders; ++cylinder) {
    std::vector<TrackSector> track;
    for (int position = 0; position < format.sectors_per_track; ++position) {
      const int logical = (cylinder - format.reserved_tracks) * format.sectors_per_track + position;
      track.push_back(
          sector(cylinder, format.first_id + position, result.logical.at(static_cast<std::size_t>(logical))));
    }
    result.disk.set_track(cylinder, 0, mfm_format::build_standard_track(track));
  }
}

void put_entry(std::vector<std::vector<std::uint8_t>>& logical, int index, int user, const char* name, const char* ext,
               int extent, int s2, int record_count, int block) {
  const std::size_t at = static_cast<std::size_t>(index * 32);
  const std::size_t sector = at / 512;
  const std::size_t in_sector = at % 512;
  auto& bytes = logical.at(sector);
  std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(in_sector), 32, 0);
  auto* entry = bytes.data() + in_sector;
  entry[0] = static_cast<std::uint8_t>(user);
  for (int i = 0; i < 8; ++i) {
    entry[1 + i] = static_cast<std::uint8_t>(name[i]);
  }
  for (int i = 0; i < 3; ++i) {
    entry[9 + i] = static_cast<std::uint8_t>(ext[i]);
  }
  entry[12] = static_cast<std::uint8_t>(extent);
  entry[14] = static_cast<std::uint8_t>(s2);
  entry[15] = static_cast<std::uint8_t>(record_count);
  entry[16] = static_cast<std::uint8_t>(block);
}

void mark_read_only(std::vector<std::vector<std::uint8_t>>& logical, int index) {
  const std::size_t at = static_cast<std::size_t>(index * 32);
  logical.at(at / 512)[at % 512 + 9] |= 0x80;
}

void mark_system(std::vector<std::vector<std::uint8_t>>& logical, int index) {
  const std::size_t at = static_cast<std::size_t>(index * 32);
  logical.at(at / 512)[at % 512 + 10] |= 0x80;
}

void write_block(CpmDisk& result, const CpmFormat& format, int block, std::uint8_t pattern) {
  const int sectors = format.block_size / 512;
  for (int part = 0; part < sectors; ++part) {
    const int logical = block * sectors + part;
    auto& bytes = result.logical.at(static_cast<std::size_t>(logical));
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      bytes[i] = static_cast<std::uint8_t>(pattern + i % 251);
    }
  }
  sync_logical(result, format);
}

} // namespace

TEST_CASE("CP/M volume listing strips attributes and skips deleted and invalid entries", "[cpmfs]") {
  CpmDisk image = make_disk(kCpcData);
  put_entry(image.logical, 0, 0, "ALPHA   ", "CO ", 0, 0, 8, 2);
  put_entry(image.logical, 1, 4, "BETA    ", "DAT", 0, 0, 2, 3);
  put_entry(image.logical, 2, 0, "SYSTEM  ", "SYS", 0, 0, 1, 4);
  mark_read_only(image.logical, 0);
  mark_system(image.logical, 2);
  std::fill_n(image.logical.at(0).begin() + 3 * 32, 32, 0xE5);
  put_entry(image.logical, 4, 16, "INVALID ", "BAD", 0, 0, 1, 5);
  sync_logical(image, kCpcData);

  const auto volume = CpmVolume::open(&image.disk);
  REQUIRE(volume);
  const auto entries = volume->list();
  REQUIRE(entries.size() == 2);
  CHECK(entries[0].name == "ALPHA");
  CHECK(entries[0].ext == "CO");
  CHECK(entries[0].read_only);
  CHECK(entries[0].size == 1024);
  CHECK(entries[1].name == "BETA");
  CHECK(entries[1].ext == "DAT");
  CHECK(entries[1].size == 256);
  CHECK(volume->read_file("SYSTEM.SYS")); // hidden from the listing, as DIR hides it, but still readable
  CHECK_FALSE(volume->read_file("INVALID.BAD"));
}

TEST_CASE("CP/M volume reads all extents and trims the last partially used record", "[cpmfs]") {
  CpmDisk image = make_disk(kCpcData);
  put_entry(image.logical, 0, 0, "MANY    ", "BIN", 0, 0, 8, 2);
  put_entry(image.logical, 1, 0, "MANY    ", "BIN", 1, 0, 5, 3);
  write_block(image, kCpcData, 2, 0x11);
  write_block(image, kCpcData, 3, 0x81);

  // Rebuild the directory after replacing the data blocks.
  put_entry(image.logical, 0, 0, "MANY    ", "BIN", 0, 0, 8, 2);
  put_entry(image.logical, 1, 0, "MANY    ", "BIN", 1, 0, 5, 3);
  sync_logical(image, kCpcData);

  const auto volume = CpmVolume::open(&image.disk);
  REQUIRE(volume);
  const auto data = volume->read_file("MANY.BIN");
  REQUIRE(data);
  REQUIRE(data->size() == 1664);
  CHECK((*data)[0] == 0x11);
  // write_block fills each 512-byte sector with pattern + (offset in the sector) % 251.
  CHECK((*data)[1023] == static_cast<std::uint8_t>(0x11 + 511 % 251));
  CHECK((*data)[1024] == 0x81);
  CHECK((*data)[1663] == static_cast<std::uint8_t>(0x81 + 127 % 251));
}

TEST_CASE("CP/M volume reads CPC and IBM parameter sets with 8-bit allocation pointers", "[cpmfs]") {
  SECTION("CPC AMSDOS data format") {
    CpmDisk image = make_disk(kCpcData);
    put_entry(image.logical, 0, 0, "CPC     ", "DAT", 0, 0, 4, 2);
    write_block(image, kCpcData, 2, 0x42);
    put_entry(image.logical, 0, 0, "CPC     ", "DAT", 0, 0, 4, 2);
    sync_logical(image, kCpcData);
    const auto volume = CpmVolume::open(&image.disk);
    REQUIRE(volume);
    const auto data = volume->read_file("CPC.DAT");
    REQUIRE(data);
    CHECK(data->size() == 512);
    CHECK((*data)[0] == 0x42);
  }

  SECTION("CPC AMSDOS system format") {
    CpmDisk image = make_disk(kCpcSystem);
    put_entry(image.logical, 0, 0, "SYS     ", "BIN", 0, 0, 4, 2);
    write_block(image, kCpcSystem, 2, 0x63);
    put_entry(image.logical, 0, 0, "SYS     ", "BIN", 0, 0, 4, 2);
    sync_logical(image, kCpcSystem);
    const auto volume = CpmVolume::open(&image.disk);
    REQUIRE(volume);
    const auto data = volume->read_file("SYS.BIN");
    REQUIRE(data);
    CHECK(data->size() == 512);
    CHECK((*data)[0] == 0x63);
  }

  SECTION("IBM CP/M-86 format") {
    CpmDisk image = make_disk(kIbmCpm86);
    put_entry(image.logical, 0, 0, "IBM     ", "DAT", 0, 0, 4, 2);
    write_block(image, kIbmCpm86, 2, 0x74);
    put_entry(image.logical, 0, 0, "IBM     ", "DAT", 0, 0, 4, 2);
    sync_logical(image, kIbmCpm86);
    const auto volume = CpmVolume::open(&image.disk);
    REQUIRE(volume);
    const auto data = volume->read_file("IBM.DAT");
    REQUIRE(data);
    CHECK(data->size() == 512);
    CHECK((*data)[0] == 0x74);
  }
}

TEST_CASE("CP/M volume handles ParaDOS allocation and damaged directory pointers", "[cpmfs]") {
  CpmDisk image = make_disk(kParaDos80);
  put_entry(image.logical, 0, 0, "PARA    ", "DAT", 0, 0, 16, 2);
  write_block(image, kParaDos80, 2, 0x85);
  put_entry(image.logical, 0, 0, "PARA    ", "DAT", 0, 0, 16, 2);
  sync_logical(image, kParaDos80);
  const auto volume = CpmVolume::open(&image.disk);
  REQUIRE(volume);
  const auto data = volume->read_file("PARA.DAT");
  REQUIRE(data);
  CHECK(data->size() == 2048);
  CHECK((*data)[0] == 0x85);

  put_entry(image.logical, 1, 0, "BADPTR  ", "DAT", 0, 0, 8, 999);
  sync_logical(image, kParaDos80);
  const auto damaged = CpmVolume::open(&image.disk);
  REQUIRE(damaged);
  CHECK_NOTHROW(damaged->read_file("BADPTR.DAT"));
  const auto bad = damaged->read_file("BADPTR.DAT");
  REQUIRE(bad);
  CHECK(bad->size() == 1024);
  CHECK(bad->empty() == false);
  CHECK((*bad)[0] == 0);
}

TEST_CASE("CP/M volume treats an empty or deleted directory safely", "[cpmfs]") {
  CpmDisk image = make_disk(kCpcData);
  for (auto& sector : image.logical) {
    std::fill(sector.begin(), sector.end(), 0xE5);
  }
  sync_logical(image, kCpcData);

  const auto volume = CpmVolume::open(&image.disk);
  REQUIRE(volume);
  CHECK(volume->list().empty());
  CHECK_FALSE(volume->read_file("NONE.DAT"));
  CHECK_NOTHROW(volume->free_kilobytes());
}
