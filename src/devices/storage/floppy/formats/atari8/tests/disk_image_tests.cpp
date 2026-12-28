// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atari8/disk_image.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace vitrine::devices::atari8 {

std::vector<std::uint8_t> atr_bad_sector_size();

TEST_CASE("Atari 8-bit: ATR sectors, enhanced density and ATR round trip", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 720 * 128);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>((atr.size() - 16) / 16);
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 128;
  atr[16] = 0x11;
  atr[16 + 128 + 127] = 0x22;
  REQUIRE(DiskImage::is_disk(atr, "test.atr"));
  const auto disk = DiskImage::load(atr, "test.atr");
  CHECK(disk.format() == DiskImage::Format::Atr);
  CHECK(disk.sector_count() == 720);
  CHECK(disk.sector_size() == 128);
  CHECK(disk.sectors_per_track() == 18);
  CHECK(disk.sector_data(1)[0] == 0x11);
  CHECK(disk.sector_data(2).back() == 0x22);
  CHECK(disk.to_atr() == atr);

  std::vector<std::uint8_t> enhanced(16 + 1040 * 128);
  enhanced[0] = 0x96;
  enhanced[1] = 0x02;
  const auto enhanced_paragraphs = static_cast<std::uint16_t>(8320);
  enhanced[2] = static_cast<std::uint8_t>(enhanced_paragraphs);
  enhanced[3] = static_cast<std::uint8_t>(enhanced_paragraphs >> 8);
  enhanced[4] = 128;
  enhanced[5] = 0;
  const auto enhanced_disk = DiskImage::load(enhanced, "enhanced.atr");
  CHECK(enhanced_disk.sector_count() == 1040);
  CHECK(enhanced_disk.enhanced());
  CHECK(enhanced_disk.sectors_per_track() == 26);
}

TEST_CASE("Atari 8-bit: XFD and DCM load sector data", "[atari8][floppy]") {
  std::vector<std::uint8_t> xfd(720 * 128);
  xfd[0] = 0x31;
  xfd[128] = 0x32;
  REQUIRE(DiskImage::is_disk(xfd, "test.xfd"));
  const auto disk = DiskImage::load(xfd, "test.xfd");
  CHECK(disk.format() == DiskImage::Format::Xfd);
  CHECK(disk.sector_data(1)[0] == 0x31);
  CHECK(disk.sector_data(2)[0] == 0x32);
  CHECK(disk.to_atr().size() == 16 + 720 * 128);

  std::vector<std::uint8_t> dcm = {0xf9, 0x80, 1, 0, 0x47};
  dcm[dcm.size() - 1] = 0xC7;
  dcm.insert(dcm.end(), 128, 0x5a);
  dcm.push_back(0x45);
  REQUIRE(DiskImage::is_disk(dcm, "test.dcm"));
  const auto decoded = DiskImage::load(dcm, "test.dcm");
  CHECK(decoded.format() == DiskImage::Format::Dcm);
  CHECK(decoded.sector_count() == 720);
  CHECK(decoded.sector_data(1)[0] == 0x5a);
  CHECK(decoded.sector_data(1).back() == 0x5a);
}

TEST_CASE("Atari 8-bit: ATX sector status, weak bits and damaged inputs", "[atari8][floppy]") {
  std::vector<std::uint8_t> atx(48);
  std::memcpy(atx.data(), "AT8X", 4);
  atx[28] = 48;
  atx.resize(48 + 304);
  atx[48] = static_cast<std::uint8_t>(48); // track chunk size low byte
  atx[49] = 1;
  atx[48 + 4] = 0;
  atx[48 + 8] = 0; // track 0
  atx[48 + 9] = 0; // side 0
  atx[48 + 10] = 1;
  atx[48 + 20] = 32;
  atx[48 + 32] = 16;
  atx[48 + 36] = 1;
  atx[48 + 40] = 1;
  atx[48 + 41] = 0x28;
  atx[48 + 42] = 0x20;
  atx[48 + 43] = 0;
  atx[48 + 44] = 64;
  atx[48 + 45] = 0;
  atx[48 + 46] = 0;
  atx[48 + 47] = 0;
  atx[48 + 48] = 8;
  atx[48 + 52] = 0x10;
  atx[48 + 53] = 0;
  atx[48 + 54] = 16;
  atx[48 + 55] = 0;
  std::fill(atx.begin() + 48 + 64, atx.end(), 0xa7);
  REQUIRE(DiskImage::is_disk(atx, "test.atx"));
  const auto disk = DiskImage::load(atx, "test.atx");
  CHECK(disk.format() == DiskImage::Format::Atx);
  CHECK(disk.sector_data(1)[0] == 0xa7);
  CHECK(disk.track(0).sectors[0].weak);

  CHECK_FALSE(DiskImage::is_disk(std::vector<std::uint8_t>{}, "empty.atx"));
  CHECK_THROWS(DiskImage::load(std::vector<std::uint8_t>{}, "empty.atx"));
  auto bad_atr = atr_bad_sector_size();
  CHECK_THROWS(DiskImage::load(bad_atr, "bad.atr"));
}

std::vector<std::uint8_t> atr_bad_sector_size() {
  std::vector<std::uint8_t> atr(16);
  atr[0] = 0x96;
  atr[1] = 0x02;
  atr[4] = 127;
  return atr;
}

} // namespace vitrine::devices::atari8
