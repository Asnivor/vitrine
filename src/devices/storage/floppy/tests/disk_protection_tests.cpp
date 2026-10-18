// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/analysis/disk_protection.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

FluxDisk one_track(const std::vector<TrackSector>& sectors) {
  FluxDisk disk;
  disk.set_track(0, 0, mfm_format::build_standard_track(sectors));
  return disk;
}

std::vector<std::uint8_t> ascii(const std::string& s, std::size_t size) {
  std::vector<std::uint8_t> a(size, 0);
  std::copy_n(s.begin(), std::min(s.size(), size), a.begin());
  return a;
}

TrackSector sector(int r, int n, std::vector<std::uint8_t> data = {}, bool crc_error = false) {
  TrackSector s;
  s.r = static_cast<std::uint8_t>(r);
  s.n = static_cast<std::uint8_t>(n);
  s.data = data.empty() ? std::vector<std::uint8_t>(static_cast<std::size_t>(128 << n), 0) : std::move(data);
  s.data_crc_error = crc_error;
  return s;
}

} // namespace

TEST_CASE("Disk protections are recognised from their structure", "[floppy][protection]") {
  // Rainbow Arts: 9 sectors, one with the non-standard id 198 and a data CRC error
  std::vector<TrackSector> ra;
  for (int i = 0; i < 9; ++i) {
    ra.push_back(sector(i == 1 ? 198 : i + 1, 2, {}, i == 1));
  }
  CHECK(detect_disk_protection(one_track(ra)) == DiskProtection::RainbowArts);

  // KBI: 10 sectors, the last a 256-byte sector with a data CRC error starting "Kxx"
  std::vector<TrackSector> kbi;
  for (int i = 0; i < 9; ++i) {
    kbi.push_back(sector(i + 1, 2));
  }
  kbi.push_back(sector(10, 1, ascii("KBI stuff", 256), true));
  CHECK(detect_disk_protection(one_track(kbi)) == DiskProtection::Kbi);

  // Prehistorik: a 4K sector with "Titus" in it
  std::vector<TrackSector> pre;
  for (int i = 0; i < 9; ++i) {
    pre.push_back(sector(i + 1, 2));
  }
  auto big = std::vector<std::uint8_t>(4096, 0);
  const std::string titus = "Titus";
  std::copy(titus.begin(), titus.end(), big.begin() + 0x1b);
  pre.push_back(sector(12, 5, big, true));
  CHECK(detect_disk_protection(one_track(pre)) == DiskProtection::Prehistorik);

  // Logo Professor: 10 sectors whose ids start at 2
  std::vector<TrackSector> logo;
  for (int i = 0; i < 10; ++i) {
    logo.push_back(sector(i + 2, 2));
  }
  CHECK(detect_disk_protection(one_track(logo)) == DiskProtection::LogoProfessor);

  // Speedlock: 9 sectors, SPEEDLOCK in the first
  std::vector<TrackSector> sl;
  auto first = std::vector<std::uint8_t>(512, 0);
  const std::string sig = "SPEEDLOCK";
  std::copy(sig.begin(), sig.end(), first.begin() + 304);
  sl.push_back(sector(1, 2, first));
  for (int i = 1; i < 9; ++i) {
    sl.push_back(sector(i + 1, 2));
  }
  CHECK(detect_disk_protection(one_track(sl)) == DiskProtection::Speedlock);

  // A plain 9-sector data disk is not flagged
  std::vector<TrackSector> plain;
  for (int i = 0; i < 9; ++i) {
    plain.push_back(sector(i + 1, 2));
  }
  CHECK(detect_disk_protection(one_track(plain)) == DiskProtection::None);
  CHECK(disk_protection_name(DiskProtection::None) == "None (or unknown)");
}

TEST_CASE("Speedlock 1989: the signature in the loader's sector, not the first", "[floppy][protection]") {
  // Chase HQ's layout: track 0 the CPC's data format (C1-C9), its loader sector C9 carrying the
  // signature; track 1 a single 8K sector, which alone reads as Long track
  std::vector<TrackSector> t0;
  for (int r = 0xC1; r <= 0xC9; ++r) {
    t0.push_back(sector(r, 2, r == 0xC9 ? ascii(std::string(321, ' ') + "SPEEDLOCK DISC PROTECTION SYSTEMS (C) 1989", 512)
                                        : std::vector<std::uint8_t>{}));
  }
  FluxDisk disk;
  disk.set_track(0, 0, mfm_format::build_standard_track(t0));
  disk.set_track(1, 0, mfm_format::build_standard_track({sector(0xC1, 6, {}, true)}));
  CHECK(detect_disk_protection(disk) == DiskProtection::Speedlock);
  // without the signature it is the long track it looks like
  t0.back() = sector(0xC9, 2);
  disk.set_track(0, 0, mfm_format::build_standard_track(t0));
  CHECK(detect_disk_protection(disk) == DiskProtection::LongTrack);
}

TEST_CASE("Real Speedlock dumps are recognised (local)", "[floppy][protection][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks";
  int checked = 0;
  for (const char* name : {"RoboCop(Fixed).dsk", "Robocop.dsk", "flux/Midnight Resistance (1990)(Ocean)(48K-128K).ipf"}) {
    const auto path = dir / name;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
      continue;
    }
    INFO(name);
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    CHECK(detect_disk_protection(load_disk_image(bytes)) == DiskProtection::Speedlock);
    ++checked;
  }
  if (checked == 0) {
    SKIP("no Speedlock dumps in tests/data/local/disks");
  }
}

namespace {

// A +3 disk: 40 tracks of nine 512-byte sectors, ids 1-9, with a +3DOS directory on track 1 holding
// a BASIC "DISK" (autostart 10) and a CODE file at 32768. Optionally a boot sector on track 0.
FluxDisk plus3_disk(bool boot_sector) {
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
  entry(1, "GAME    ", "BIN", 8, 3);
  const auto header = [&](int block, int type, int length, int p1) {
    auto& h = logical[static_cast<std::size_t>(block * 2)];
    const std::string sig = "PLUS3DOS";
    std::fill(h.begin(), h.end(), 0);
    std::copy(sig.begin(), sig.end(), h.begin());
    h[15] = static_cast<std::uint8_t>(type);
    h[16] = static_cast<std::uint8_t>(length & 0xFF);
    h[17] = static_cast<std::uint8_t>(length >> 8);
    h[18] = static_cast<std::uint8_t>(p1 & 0xFF);
    h[19] = static_cast<std::uint8_t>(p1 >> 8);
  };
  header(2, 0, 100, 10);       // BASIC, LINE 10
  header(3, 3, 1000, 32768);   // CODE 32768,1000
  FluxDisk disk;
  for (int c = 0; c < 40; ++c) {
    std::vector<TrackSector> t;
    for (int r = 1; r <= 9; ++r) {
      TrackSector s;
      s.c = static_cast<std::uint8_t>(c);
      s.r = static_cast<std::uint8_t>(r);
      s.n = 2;
      s.data = c == 0 ? std::vector<std::uint8_t>(512, 0) : logical[static_cast<std::size_t>((c - 1) * 9 + r - 1)];
      if (c == 0 && r == 1 && boot_sector) {
        s.data[0] = 3;  // the bytes add up to 3
      }
      t.push_back(std::move(s));
    }
    disk.set_track(c, 0, mfm_format::build_standard_track(t));
  }
  return disk;
}

} // namespace

TEST_CASE("A plain +3 disk is not taken for a protection", "[floppy][protection]") {
  CHECK(detect_disk_protection(plus3_disk(false)) == DiskProtection::None);  // ids 1-9 are not Exopal's
}

TEST_CASE("Disk information: the +3DOS catalogue with its headers, and the boot sector", "[floppy][diskinfo]") {
  const auto report = analyse_disk(plus3_disk(true));
  CHECK(report.cylinders == 40);
  CHECK(report.usual_sectors == 9);
  CHECK(report.usual_n == 2);
  CHECK(report.boot_sector);
  CHECK(report.filesystem == "+3DOS");
  REQUIRE(report.files.size() == 2u);
  CHECK(report.files[0].name == "DISK");
  CHECK(report.files[0].kind == "BASIC");
  CHECK(report.files[0].autostart == 10);
  CHECK(report.files[1].name == "GAME.BIN");
  CHECK(report.files[1].kind == "CODE");
  CHECK(report.files[1].address == 32768);
  CHECK(report.files[1].length == 1000);
  CHECK(std::ranges::none_of(report.tracks, [&](const TrackReport& t) { return unusual(report, t); }));
  CHECK_FALSE(analyse_disk(plus3_disk(false)).boot_sector);
}
