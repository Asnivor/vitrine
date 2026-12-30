// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atari8/disk_image.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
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

TEST_CASE("Atari 8-bit: sector numbers map to tracks and copies", "[atari8][floppy]") {
  DiskImage disk;
  disk.format(128, 18);
  // Sector 18 is the last sector of track 0; sector 19 starts track 1.
  CHECK(disk.track_of(18) == 0);
  CHECK(disk.track_of(19) == 1);
  CHECK(disk.track(0).numbers.size() == 18);
  CHECK(disk.track(1).numbers[0] == 1);

  disk.format(128, 26);
  // Enhanced density adds 8 sectors to each track, so sector 27 starts track 1.
  CHECK(disk.track_of(26) == 0);
  CHECK(disk.track_of(27) == 1);
  CHECK(disk.track(0).numbers.size() == 26);
  CHECK(disk.track(1).numbers[0] == 1);
  CHECK(disk.track_of(1040) == 39);
  CHECK(disk.track_of(1041) == 40);
}

TEST_CASE("Atari 8-bit: padded double-density ATR keeps all 256-byte sectors", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 720 * 256);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::size_t paragraphs = (atr.size() - 16) / 16;
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 0;
  atr[5] = 1;
  atr[6] = static_cast<std::uint8_t>(paragraphs >> 16);

  // The three boot sectors and sector 4 occupy 256-byte slots in a padded ATR.
  std::fill(atr.begin() + 16, atr.begin() + 16 + 256, 0x11);
  std::fill(atr.begin() + 272, atr.begin() + 272 + 256, 0x22);
  std::fill(atr.begin() + 528, atr.begin() + 528 + 256, 0x33);
  std::fill(atr.begin() + 784, atr.begin() + 784 + 256, 0x44);

  const auto disk = DiskImage::load(atr, "padded.atr");
  CHECK(disk.sector_count() == 720);
  CHECK(disk.sector_size() == 256);
  CHECK(disk.size_of(1) == 128);
  CHECK(disk.size_of(4) == 256);
  CHECK(disk.sector_data(1)[0] == 0x11);
  CHECK(disk.sector_data(2)[0] == 0x22);
  CHECK(disk.sector_data(3)[0] == 0x33);
  CHECK(disk.sector_data(4)[0] == 0x44);
}

TEST_CASE("Atari 8-bit: ATR reload continues writes and keeps the disk alike", "[atari8][floppy]") {
  DiskImage first;
  first.format(128, 26);
  std::vector<std::uint8_t> first_data(128, 0x3C);
  REQUIRE(first.write(26, first_data));

  // Save the disk's user-visible state as ATR, half-way through a write sequence.
  const auto saved = first.to_atr();
  auto second = DiskImage::load(saved, "saved.atr");

  std::vector<std::uint8_t> later_data(128, 0x69);
  REQUIRE(first.write(27, later_data));
  REQUIRE(second.write(27, later_data));
  CHECK(first.sector_data(26)[0] == 0x3C);
  CHECK(second.sector_data(26)[0] == 0x3C);
  CHECK(first.sector_data(27)[127] == 0x69);
  CHECK(second.sector_data(27)[127] == 0x69);
  CHECK(first.to_atr() == second.to_atr());
}

TEST_CASE("Atari 8-bit: missing and out-of-range sectors never report data", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 720 * 128);
  atr[0] = 0x96;
  atr[1] = 0x02;
  atr[4] = 128;
  DiskImage disk = DiskImage::load(atr, "range.atr");

  CHECK(disk.sector_data(0).empty());
  CHECK(disk.sector_data(721).empty());
  CHECK(disk.sector_data(-1).empty());
  CHECK_FALSE(disk.write(-1, std::vector<std::uint8_t>(128, 0)));
}

} // namespace vitrine::devices::atari8

TEST_CASE("Atari 8-bit: formatting single density makes 720 blank sectors", "[atari8][floppy]") {
  std::vector<std::uint8_t> image(16 + 720 * 128);
  image[0] = 0x96;
  image[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>((image.size() - 16) / 16);
  image[2] = static_cast<std::uint8_t>(paragraphs);
  image[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  image[4] = 128;
  auto disk = vitrine::devices::atari8::DiskImage::load(image, "blank.atr");
  disk.format(128, 18);

  CHECK(disk.format() == vitrine::devices::atari8::DiskImage::Format::Atr);
  CHECK(disk.sector_count() == 720);
  CHECK(disk.sectors_per_track() == 18);
  CHECK(disk.sector_size() == 128);
  CHECK(disk.tracks() == 40); // 720 sectors is 40 full 18-sector tracks
  CHECK(disk.size_of(1) == 128);
  CHECK(disk.size_of(720) == 128);
  CHECK(disk.track_of(1) == 0);
  CHECK(disk.track_of(720) == 39);
  CHECK(disk.track(0).sectors.size() == 18);
  CHECK(disk.dirty());
  CHECK(disk.changes() == 1);
  const auto sector = disk.sector_data(720);
  REQUIRE(sector.size() == 128);
  CHECK(sector.front() == 0);
  CHECK(sector.back() == 0);
}

TEST_CASE("Atari 8-bit: formatting enhanced and double density selects the right sizes", "[atari8][floppy]") {
  vitrine::devices::atari8::DiskImage disk;

  disk.format(128, 26);
  CHECK(disk.sector_count() == 1040); // 40 tracks by 26 sectors
  CHECK(disk.sectors_per_track() == 26);
  CHECK(disk.enhanced());
  CHECK(disk.size_of(3) == 128);
  CHECK(disk.size_of(4) == 128);

  disk.format(256, 18);
  CHECK(disk.sector_count() == 720); // double density has 18 sectors per track
  CHECK(disk.sectors_per_track() == 18);
  CHECK_FALSE(disk.enhanced());
  CHECK(disk.sector_size() == 256);
  CHECK(disk.size_of(3) == 128); // the three boot sectors stay 128 bytes
  CHECK(disk.size_of(4) == 256);
  CHECK(disk.track_of(4) == 0);
  CHECK(disk.track_of(19) == 1);
}

TEST_CASE("Atari 8-bit: sector writes are ranged and update dirty change state", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 720 * 128);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>((atr.size() - 16) / 16);
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 128;
  auto disk = vitrine::devices::atari8::DiskImage::load(atr, "writes.atr");

  CHECK_FALSE(disk.write(0, std::span<const std::uint8_t>{}));
  CHECK_FALSE(disk.write(721, std::span<const std::uint8_t>{}));
  CHECK_FALSE(disk.dirty());
  CHECK(disk.changes() == 0);

  std::vector<std::uint8_t> data(128, 0xA5);
  REQUIRE(disk.write(720, data));
  // Sectors are numbered 1 through 720, and a successful write is one visible change.
  CHECK(disk.dirty());
  CHECK(disk.changes() == 1);
  CHECK(disk.sector_data(720)[0] == 0xA5);
  CHECK(disk.sector_data(720).back() == 0xA5);
  CHECK(disk.track(39).numbers.size() == 18);
}

TEST_CASE("Atari 8-bit: unpadded double-density ATR keeps all 720 sector sizes", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 183936);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>(183936 / 16);
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 0;
  atr[5] = 1;
  atr[16] = 0x11;
  atr[16 + 128] = 0x22;
  atr[16 + 256] = 0x33;
  atr[16 + 384] = 0x44;

  REQUIRE(vitrine::devices::atari8::DiskImage::is_disk(atr, "double.atr"));
  const auto disk = vitrine::devices::atari8::DiskImage::load(atr, "double.atr");
  CHECK(disk.sector_size() == 256);
  CHECK(disk.sector_count() == 720);
  CHECK(disk.sectors_per_track() == 18);
  CHECK(disk.size_of(1) == 128);
  CHECK(disk.size_of(2) == 128);
  CHECK(disk.size_of(3) == 128);
  CHECK(disk.size_of(4) == 256);
  CHECK(disk.sector_data(1)[0] == 0x11);
  CHECK(disk.sector_data(2)[0] == 0x22);
  CHECK(disk.sector_data(3)[0] == 0x33);
  CHECK(disk.sector_data(4)[0] == 0x44);
  CHECK(disk.to_atr() == atr);
}

TEST_CASE("Atari 8-bit: an ATR savestate continues the same sector writes", "[atari8][floppy]") {
  std::vector<std::uint8_t> atr(16 + 720 * 128);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>((atr.size() - 16) / 16);
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 128;

  auto first = vitrine::devices::atari8::DiskImage::load(atr, "save.atr");
  std::vector<std::uint8_t> halfway(128, 0x37);
  REQUIRE(first.write(4, halfway));
  const auto saved = first.to_atr();
  auto second = vitrine::devices::atari8::DiskImage::load(saved, "restore.atr");

  std::vector<std::uint8_t> next(128, 0xC9);
  REQUIRE(first.write(5, next));
  REQUIRE(second.write(5, next));
  // Both halves continue from the same sector data and produce identical later writes.
  CHECK(first.sector_data(4)[0] == 0x37);
  CHECK(second.sector_data(4)[0] == 0x37);
  CHECK(first.sector_data(5)[0] == 0xC9);
  CHECK(second.sector_data(5)[0] == 0xC9);
  CHECK(first.to_atr() == second.to_atr());
}

namespace vitrine::devices::atari8 {

TEST_CASE("Atari 8-bit: every short ATR prefix is usable or throws runtime_error", "[atari8][floppy][damage]") {
  std::vector<std::uint8_t> atr(16 + 720 * 128);
  atr[0] = 0x96;
  atr[1] = 0x02;
  const std::uint16_t paragraphs = static_cast<std::uint16_t>((atr.size() - 16) / 16);
  atr[2] = static_cast<std::uint8_t>(paragraphs);
  atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
  atr[4] = 128;
  for (std::size_t length = 0; length < 300; ++length) {
    const auto prefix = std::span<const std::uint8_t>(atr).first(length);
    try {
      const DiskImage disk = DiskImage::load(prefix, "cut.atr");
      CHECK(disk.sector_count() >= 0);
    } catch (const std::runtime_error&) {
    }
  }
}

TEST_CASE("Atari 8-bit: hostile ATR sector sizes and paragraph counts are refused or bounded",
          "[atari8][floppy][damage]") {
  for (std::uint16_t sector_size : {std::uint16_t{0}, std::uint16_t{127}, std::uint16_t{255}, std::uint16_t{65535}}) {
    std::vector<std::uint8_t> atr(16);
    atr[0] = 0x96;
    atr[1] = 0x02;
    atr[4] = static_cast<std::uint8_t>(sector_size);
    atr[5] = static_cast<std::uint8_t>(sector_size >> 8);
    try {
      const DiskImage disk = DiskImage::load(atr, "hostile.atr");
      CHECK(disk.sector_count() <= 1040);
      CHECK(disk.tracks() <= 40);
    } catch (const std::runtime_error&) {
    }
  }

  for (std::uint32_t paragraphs : {0u, 1u, 0xFFFFu, 0xFFFFFFFFu}) {
    std::vector<std::uint8_t> atr(16);
    atr[0] = 0x96;
    atr[1] = 0x02;
    atr[2] = static_cast<std::uint8_t>(paragraphs);
    atr[3] = static_cast<std::uint8_t>(paragraphs >> 8);
    atr[4] = 128;
    atr[6] = static_cast<std::uint8_t>(paragraphs >> 16);
    atr[7] = static_cast<std::uint8_t>(paragraphs >> 24);
    try {
      const DiskImage disk = DiskImage::load(atr, "hostile.atr");
      CHECK(disk.sector_count() <= 1040);
      CHECK(disk.tracks() <= 40);
    } catch (const std::runtime_error&) {
    }
  }
}

TEST_CASE("Atari 8-bit: empty, zero and FF-only DCM inputs are refused", "[atari8][floppy][damage]") {
  CHECK_FALSE(DiskImage::is_disk(std::vector<std::uint8_t>{}, "empty.dcm"));
  CHECK_THROWS_AS(DiskImage::load(std::vector<std::uint8_t>{}, "empty.dcm"), std::runtime_error);
  for (std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(300, byte);
    CHECK_THROWS_AS(DiskImage::load(image, "hostile.dcm"), std::runtime_error);
  }
}

TEST_CASE("Atari 8-bit: short DCM records and compressed runs end cleanly", "[atari8][floppy][damage]") {
  const std::array<std::vector<std::uint8_t>, 5> cuts{
      std::vector<std::uint8_t>{0xF9}, std::vector<std::uint8_t>{0xF9, 0x80},
      std::vector<std::uint8_t>{0xF9, 0x80, 1, 0}, std::vector<std::uint8_t>{0xF9, 0x80, 1, 0, 0x43},
      std::vector<std::uint8_t>{0xF9, 0x80, 1, 0, 0xC3, 0xFF}};
  for (const auto& cut : cuts) {
    CHECK_THROWS_AS(DiskImage::load(cut, "cut.dcm"), std::runtime_error);
  }

  std::vector<std::uint8_t> run = {0xF9, 0x80, 1, 0, 0x43, 0x7F};
  run.insert(run.end(), 128, 0x5A);
  try {
    const DiskImage disk = DiskImage::load(run, "run.dcm");
    CHECK(disk.sector_count() <= 720);
  } catch (const std::runtime_error&) {
  }
}

TEST_CASE("Atari 8-bit: hostile ATX track offsets and chunk sizes are refused or bounded", "[atari8][floppy][damage]") {
  for (std::uint32_t track_offset : {0u, 48u, 0xFFFFu, 0xFFFFFFFFu}) {
    std::vector<std::uint8_t> atx(48);
    atx[0] = 'A';
    atx[1] = 'T';
    atx[2] = '8';
    atx[3] = 'X';
    atx[28] = static_cast<std::uint8_t>(track_offset);
    atx[29] = static_cast<std::uint8_t>(track_offset >> 8);
    atx[30] = static_cast<std::uint8_t>(track_offset >> 16);
    atx[31] = static_cast<std::uint8_t>(track_offset >> 24);
    try {
      const DiskImage disk = DiskImage::load(atx, "hostile.atx");
      CHECK(disk.tracks() <= 80);
    } catch (const std::runtime_error&) {
    }
  }
  std::vector<std::uint8_t> atx(80);
  atx[0] = 'A';
  atx[1] = 'T';
  atx[2] = '8';
  atx[3] = 'X';
  atx[28] = 48;
  atx[48] = 0xFF;
  atx[49] = 0xFF;
  atx[50] = 0xFF;
  atx[51] = 0xFF;
  try {
    const DiskImage disk = DiskImage::load(atx, "hostile.atx");
    CHECK(disk.tracks() <= 80);
  } catch (const std::runtime_error&) {
  }
}

} // namespace vitrine::devices::atari8
