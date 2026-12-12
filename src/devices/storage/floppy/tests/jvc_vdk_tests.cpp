// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon's disk images (devices/storage/floppy/formats/jvc_vdk): VDK and JVC read and written back, and JVC's
// geometry rules.

#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine::devices;

namespace {

// a 40-track image whose every sector holds its own position
std::vector<std::uint8_t> sectors(int cylinders, int heads) {
  std::vector<std::uint8_t> d(static_cast<std::size_t>(cylinders * heads * 18 * 256));
  for (std::size_t i = 0; i < d.size(); ++i) {
    d[i] = static_cast<std::uint8_t>((i / 256) ^ (i & 0xFF));
  }
  return d;
}

std::vector<std::uint8_t> sector_of(const FluxDisk& disk, int c, int h, int r) {
  WeakBitRng rng;
  for (const auto& s : mfm_format::decode_sectors(*disk.track(c, h), rng)) {
    if (s.r == r) return s.data;
  }
  return {};
}

} // namespace

TEST_CASE("JVC/VDK: a VDK reads with its geometry and writes back the same", "[jvc_vdk]") {
  auto body = sectors(40, 2);
  std::vector<std::uint8_t> vdk = {'d', 'k', 12, 0, 0x10, 0x10, 'X', 0, 40, 2, 1, 0};
  vdk.insert(vdk.end(), body.begin(), body.end());
  REQUIRE(is_vdk(vdk));
  const auto disk = flux_from_vdk(vdk);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 2);
  CHECK(disk.write_protected);
  const auto s = sector_of(disk, 3, 1, 5);  // cylinder 3, side 1, sector 5: the (3*2+1)*18+4'th
  REQUIRE(s.size() == 256);
  CHECK(std::equal(s.begin(), s.end(), body.begin() + static_cast<std::ptrdiff_t>(((3 * 2 + 1) * 18 + 4) * 256)));
  const auto back = vdk_from_flux(disk);
  REQUIRE(back.size() == vdk.size());
  CHECK(std::equal(back.begin() + 12, back.end(), body.begin()));
}

TEST_CASE("JVC/VDK: a headerless JVC: one side, or two when DragonDOS's directory says so", "[jvc_vdk]") {
  auto ss = sectors(40, 1);
  CHECK(is_jvc_size(ss));
  auto disk = flux_from_jvc(ss);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 1);
  CHECK(jvc_from_flux(disk) == ss);

  auto ds = sectors(40, 2);
  // the directory's geometry bytes at cylinder 20 side 0 sector 1: 40 tracks, 36 sectors a cylinder
  const std::size_t dir = 20 * 36 * 256;
  ds[dir + 0xFC] = 40;
  ds[dir + 0xFD] = 36;
  disk = flux_from_jvc(ds);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 2);
  // the same size without the directory's say: 80 single-sided tracks
  auto ss80 = sectors(80, 1);
  disk = flux_from_jvc(ss80);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 1);
}

TEST_CASE("JVC/VDK: a JVC header gives the geometry", "[jvc_vdk]") {
  auto body = sectors(35, 2);
  std::vector<std::uint8_t> jvc = {18, 2};
  jvc.insert(jvc.end(), body.begin(), body.end());
  const auto disk = flux_from_jvc(jvc);
  CHECK(disk.cylinders() == 35);
  CHECK(disk.sides() == 2);
  CHECK(jvc_from_flux(disk) == jvc);
}
