// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Disk information analysis: standard and irregular MFM tracks, plus D64/D71/G64 CBM DOS reports
// and disks that have no formatted tracks.

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

TrackSector mfm_sector(std::uint8_t r, bool deleted = false) {
  TrackSector sector;
  sector.c = 0;
  sector.h = 0;
  sector.r = r;
  sector.n = 2;
  sector.deleted = deleted;
  sector.data.assign(512, 0);
  return sector;
}

FluxDisk plus3_disk() {
  std::vector<std::vector<std::uint8_t>> logical(9 * 39, std::vector<std::uint8_t>(512, 0xE5));
  auto& dir = logical[0];
  const auto entry = [&](int index, const char* name, const char* ext, int records, int block) {
    auto* e = dir.data() + index * 32;
    std::fill(e, e + 32, 0);
    e[0] = 0;
    for (int i = 0; i < 8; ++i) {
      e[1 + i] = static_cast<std::uint8_t>(name[i]);
    }
    for (int i = 0; i < 3; ++i) {
      e[9 + i] = static_cast<std::uint8_t>(ext[i]);
    }
    e[15] = static_cast<std::uint8_t>(records);
    e[16] = static_cast<std::uint8_t>(block);
  };
  entry(0, "DISK    ", "   ", 2, 2);
  entry(1, "HELLO   ", "BAS", 2, 3);

  const auto header = [&](int block, int type, int length, int parameter) {
    auto& h = logical[static_cast<std::size_t>(block * 2)];
    std::fill(h.begin(), h.end(), 0);
    const std::string signature = "PLUS3DOS";
    std::copy(signature.begin(), signature.end(), h.begin());
    h[15] = static_cast<std::uint8_t>(type);
    h[16] = static_cast<std::uint8_t>(length & 0xFF);
    h[17] = static_cast<std::uint8_t>(length >> 8);
    h[18] = static_cast<std::uint8_t>(parameter & 0xFF);
    h[19] = static_cast<std::uint8_t>(parameter >> 8);
  };
  header(2, 0, 100, 10);
  header(3, 0, 200, 20);

  FluxDisk disk;
  for (int c = 0; c < 40; ++c) {
    std::vector<TrackSector> sectors;
    for (int r = 1; r <= 9; ++r) {
      TrackSector sector;
      sector.c = static_cast<std::uint8_t>(c);
      sector.h = 0;
      sector.r = static_cast<std::uint8_t>(r);
      sector.n = 2;
      sector.data = c == 0 ? std::vector<std::uint8_t>(512, 0) : logical[static_cast<std::size_t>((c - 1) * 9 + r - 1)];
      sectors.push_back(std::move(sector));
    }
    disk.set_track(c, 0, mfm_format::build_standard_track(sectors));
  }
  return disk;
}

std::size_t d64_sector_offset(int track) {
  if (track <= 17) {
    return static_cast<std::size_t>(track - 1) * 21;
  }
  if (track <= 24) {
    return 357 + static_cast<std::size_t>(track - 18) * 19;
  }
  if (track <= 30) {
    return 490 + static_cast<std::size_t>(track - 25) * 18;
  }
  return 598 + static_cast<std::size_t>(track - 31) * 17;
}

std::vector<std::uint8_t> make_d64() {
  std::vector<std::uint8_t> d64(683 * 256, 0);
  for (std::size_t i = 0; i < d64.size(); ++i) {
    d64[i] = static_cast<std::uint8_t>((i / 256) * 7 + i);
  }

  const auto bam_offset = d64_sector_offset(18) * 256;
  auto* bam = d64.data() + bam_offset;
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41;
  for (int track = 1; track <= 35; ++track) {
    bam[4 + 4 * (track - 1)] = static_cast<std::uint8_t>(track == 18   ? 0
                                                         : track <= 17 ? 21
                                                         : track <= 24 ? 19
                                                         : track <= 30 ? 18
                                                                       : 17);
  }
  std::fill(bam + 0x90, bam + 0xA0, 0xA0);
  std::copy_n("TEST DISK", 9, bam + 0x90);
  bam[0xA2] = '0';
  bam[0xA3] = '1';
  bam[0xA5] = '2';
  bam[0xA6] = 'A';

  const auto dir_offset = d64_sector_offset(18) * 256 + 256;
  auto* dir = d64.data() + dir_offset;
  std::fill(dir, dir + 256, 0); // unused directory slots are empty (type 0), not the filler pattern
  const auto entry = [&](int index, std::uint8_t type, const char* name, int blocks) {
    auto* e = dir + index * 32;
    std::fill(e, e + 32, 0);
    e[2] = type;
    std::fill(e + 5, e + 21, 0xA0);
    const int length = static_cast<int>(std::char_traits<char>::length(name));
    std::copy_n(name, length, e + 5);
    e[0x1E] = static_cast<std::uint8_t>(blocks & 0xFF);
    e[0x1F] = static_cast<std::uint8_t>(blocks >> 8);
  };
  entry(0, 0x82, "HELLO", 5);
  entry(1, 0x81, "WORLD", 3);
  return d64;
}

} // namespace

TEST_CASE("Disk information: a standard MFM +3 disk lists its geometry and catalogue", "[diskinfo]") {
  const auto report = analyse_disk(plus3_disk());

  CHECK(report.cylinders == 40);
  CHECK(report.sides == 1);
  CHECK(report.usual_sectors == 9);
  CHECK(report.usual_n == 2);
  CHECK(report.filesystem == "+3DOS");
  REQUIRE(report.files.size() == 2);
  CHECK(report.files[0].name == "DISK");
  CHECK(report.files[0].kind == "BASIC");
  CHECK(report.files[0].autostart == 10);
  CHECK(report.files[1].name == "HELLO.BAS");
  CHECK(report.files[1].kind == "BASIC");
  CHECK(report.files[1].autostart == 20);
  CHECK(report.tracks.size() == 40);
  REQUIRE(report.tracks[0].sectors.size() == 9);
  CHECK(report.tracks[0].sectors[0].data_bytes == 512);
  CHECK_FALSE(std::ranges::any_of(report.tracks, [&](const TrackReport& track) { return unusual(report, track); }));
}

TEST_CASE("Disk information: irregular MFM tracks are marked", "[diskinfo]") {
  auto disk = plus3_disk();
  std::vector<TrackSector> short_track;
  for (int r = 1; r <= 8; ++r) {
    short_track.push_back(mfm_sector(static_cast<std::uint8_t>(r)));
  }
  disk.set_track(5, 0, mfm_format::build_standard_track(short_track));

  std::vector<TrackSector> deleted_track;
  for (int r = 1; r <= 9; ++r) {
    deleted_track.push_back(mfm_sector(static_cast<std::uint8_t>(r), r == 4));
  }
  disk.set_track(6, 0, mfm_format::build_standard_track(deleted_track));

  const auto report = analyse_disk(disk);
  const auto& short_report = report.tracks[static_cast<std::size_t>(5)];
  const auto& deleted_report = report.tracks[static_cast<std::size_t>(6)];
  REQUIRE(short_report.sectors.size() == 8);
  CHECK(unusual(report, short_report));
  REQUIRE(deleted_report.sectors.size() == 9);
  CHECK(deleted_report.sectors[3].deleted);
  CHECK(unusual(report, deleted_report));
}

TEST_CASE("GCR disk information: D64 DOS name, files and BAM", "[diskinfo][gcr]") {
  const auto d64 = make_d64();
  REQUIRE(is_d64(d64));
  const auto disk = load_d64(d64);
  const auto report = gcr_disk_report(disk, "test.d64");

  CHECK(report.cylinders == 35);
  CHECK(report.sides == 1);
  CHECK(report.layout == "17 to 21 sectors of 256 bytes (four speed zones)");
  CHECK(report.filesystem == "CBM DOS 2.6");
  CHECK(report.label == "TEST DISK, 01");
  REQUIRE(report.files.size() == 2);
  CHECK(report.files[0].name == "HELLO");
  CHECK(report.files[0].detail == "PRG, 5 blocks");
  CHECK(report.files[0].size == 5 * 254);
  CHECK(report.files[1].name == "WORLD");
  CHECK(report.files[1].detail == "SEQ, 3 blocks");
  CHECK(report.files[1].size == 3 * 254);
  CHECK(report.free_bytes == 664 * 254);
  CHECK(report.tracks.size() == 35);
  CHECK(report.tracks[17].sectors.size() == gcr_sectors(18));
}

TEST_CASE("GCR disk information: D71 and G64 are decoded", "[diskinfo][gcr]") {
  const auto d64 = make_d64();
  std::vector<std::uint8_t> d71(d64);
  d71.resize(1366 * 256, 0);
  for (std::size_t i = 683 * 256; i < d71.size(); ++i) {
    d71[i] = static_cast<std::uint8_t>(i);
  }
  REQUIRE(is_d71(d71));
  const auto d71_disk = load_gcr_disk(d71);
  CHECK(d71_disk.double_sided);
  const auto d71_report = gcr_disk_report(d71_disk, "test.d71");
  CHECK(d71_report.filesystem == "CBM DOS 2.6");
  CHECK(d71_report.free_bytes == 664 * 254);

  const auto g64 = to_g64(load_gcr_disk(d64));
  REQUIRE(is_g64(g64));
  const auto g64_report = gcr_disk_report(load_g64(g64), "test.g64");
  CHECK(g64_report.filesystem == "CBM DOS 2.6");
  CHECK(g64_report.label == "TEST DISK, 01");
  REQUIRE(g64_report.files.size() == 2);
  CHECK(g64_report.files[0].name == "HELLO");
}

TEST_CASE("Disk information: an unformatted disk is reported without crashing", "[diskinfo]") {
  FluxDisk disk;
  disk.declare_geometry(40, 2);
  const auto report = analyse_disk(disk);

  CHECK(report.cylinders == 40);
  CHECK(report.sides == 2);
  CHECK(report.usual_sectors == 0);
  CHECK(report.usual_n == 0);
  CHECK(report.filesystem.empty());
  CHECK(report.files.empty());
  REQUIRE(report.tracks.size() == 80);
  CHECK_FALSE(report.tracks[0].present);
  CHECK_FALSE(report.tracks[79].present);
}
