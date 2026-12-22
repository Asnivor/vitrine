// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/quickdisk/quickdisk.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

using namespace vitrine::devices;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::filesystem::path find_first(const std::filesystem::path& folder, const std::string& extension) {
  if (!std::filesystem::exists(folder)) {
    return {};
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
    auto ext = entry.path().extension().string();
    for (auto& c : ext) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (entry.is_regular_file() && ext == extension) {
      return entry.path();
    }
  }
  return {};
}

// Reads the blocks off a disk the way the MZ-1E14's ROM does, through the interface at the MZ-700's clock: motor
// on, wait for ready, hunt for &16 &16 with sync characters inhibited, then the CRC checker on from the mark; each
// block's CRC is checked after reading one character past it. Returns the blocks' first bytes after the mark.
struct BlockReader {
  static constexpr std::int64_t kCpuHz = 3'546'894;
  QuickDiskInterface qd{kCpuHz};
  std::int64_t now = 0;

  void out(int offset, std::uint8_t value) { qd.write(offset, value, now += 11); }
  std::uint8_t in(int offset) { return qd.read(offset, now += 11); }
  void wait(std::int64_t cycles) { qd.advance(now += cycles); }

  // Returns false on a timeout.
  bool read_block(std::vector<std::uint8_t>& out_bytes, std::size_t length, bool& crc_ok) {
    wait(kCpuHz * 110 / 1000);  // SYNCL1's 110 ms before hunting, which carries the head past a block's tail
    // The ROM's SIOLD table (the receiver loaded but off), then SYNCL's hunt with the receiver on.
    for (const int value : {0x58, 0x04, 0x10, 0x05, 0x04, 0x03, 0xD0, 0x06, 0x16, 0x07, 0x16}) {
      out(2, static_cast<std::uint8_t>(value));
    }
    out(2, 0x03);
    out(2, 0xD3);
    for (int i = 0; i < 2'000'000 && qd.sio().hunting(0); ++i) {
      wait(64);
    }
    if (qd.sio().hunting(0)) {
      return false;
    }
    out(2, 0x03);
    out(2, 0xC3);
    while ((in(2) & Z80Sio::kRr0RxAvailable) == 0) {
      wait(16);
    }
    out(2, 0x03);
    out(2, 0xC9);
    out_bytes.clear();
    for (std::size_t i = 0; i < length + 3; ++i) {
      while ((in(2) & Z80Sio::kRr0RxAvailable) == 0) {
        wait(16);
      }
      out_bytes.push_back(in(0));
    }
    out(2, 0x01);
    crc_ok = (in(2) & Z80Sio::kRr1CrcError) == 0;
    out_bytes.resize(length);
    return true;
  }
};

} // namespace

TEST_CASE("Quick Disk: the CRC is CRC-16 from zero, low bit first", "[quickdisk]") {
  // A block from TOSEC's SPARROW.qdf: &A5 &02 and its CRC &91FA.
  const std::vector<std::uint8_t> block = {0xA5, 0x02};
  CHECK(quick_disk_crc(block) == 0x91FA);
}

TEST_CASE("Quick Disk: the blank disk is FlashFloppy's, and .qd writes back bit for bit", "[quickdisk]") {
  const auto blank = blank_quick_disk();
  CHECK(blank.format == QuickDiskImage::Format::kQd);
  CHECK(blank.window_start == 12'713u * 4);
  CHECK(blank.window_end == 177'989u * 4);
  // A flux reversal every four cells reads as alternating data bits.
  CHECK(blank.bits[100] != blank.bits[101]);
  const auto written = write_quick_disk(blank);
  const auto again = read_quick_disk(written, "qd");
  REQUIRE(again.has_value());
  CHECK(again->bits == blank.bits);
  CHECK(again->window_start == blank.window_start);
}

TEST_CASE("Quick Disk: .qdf reads and writes back its window", "[quickdisk]") {
  std::vector<std::uint8_t> qdf = {'-', 'Q', 'D', ' ', 'f', 'o', 'r', 'm', 'a', 't', '-', 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  for (int i = 0; i < 81'920; ++i) {
    qdf.push_back(static_cast<std::uint8_t>(i * 7));
  }
  const auto image = read_quick_disk(qdf, "qdf");
  REQUIRE(image.has_value());
  CHECK(image->window_end - image->window_start == 81'920u * 8);
  CHECK(write_quick_disk(*image) == qdf);
}

TEST_CASE("Quick Disk: the drive is ready inside the window, and a write is recorded", "[quickdisk]") {
  QuickDiskDrive drive;
  drive.insert(blank_quick_disk());
  CHECK(!drive.ready());
  drive.set_motor(true);
  CHECK(!drive.ready());  // the head starts outside the window
  while (drive.position() < drive.image().window_start) {
    drive.step(false, false);
  }
  CHECK(drive.ready());
  const auto at = drive.position();
  drive.step(true, true);
  drive.step(true, false);
  CHECK(drive.dirty());
  CHECK(drive.image().bits[at] == 1);
  CHECK(drive.image().bits[at + 1] == 0);
  drive.set_motor(false);
  CHECK(drive.position() == 0);
}

TEST_CASE("Quick Disk: an MZ-800 .qdf reads through the SIO with good CRCs (local)", "[quickdisk][local]") {
  const auto path = find_first(local() / "mz" / "tosec-2025", ".qdf");
  if (path.empty()) {
    SKIP("No .qdf image in tests/data/local/mz/tosec-2025");
  }
  const auto image = read_quick_disk(read_file(path), "qdf");
  REQUIRE(image.has_value());
  BlockReader reader;
  reader.qd.drive().insert(*image);
  reader.qd.reset();
  reader.out(3, 0x05);
  reader.out(3, 0x80);  // motor on (DTR B)
  for (int i = 0; i < 200'000 && !reader.qd.drive().ready(); ++i) {
    reader.wait(64);
  }
  REQUIRE(reader.qd.drive().ready());
  std::vector<std::uint8_t> bytes;
  bool crc_ok = false;
  // The first block: the mark and the number of blocks that follow.
  REQUIRE(reader.read_block(bytes, 2, crc_ok));
  CHECK(bytes[0] == 0xA5);
  CHECK(crc_ok);
  // The file's header block: the mark, type 0, its 64-byte length.
  REQUIRE(reader.read_block(bytes, 68, crc_ok));
  CHECK(bytes[0] == 0xA5);
  CHECK(bytes[1] == 0x00);
  CHECK(bytes[2] == 0x40);
  CHECK(crc_ok);
}

TEST_CASE("Quick Disk: Unicard's .mzq is rebuilt with good CRCs (local)", "[quickdisk][local]") {
  const auto path = find_first(local() / "mz" / "unicard", ".mzq");
  if (path.empty()) {
    SKIP("No .mzq image in tests/data/local/mz/unicard");
  }
  const auto image = read_quick_disk(read_file(path), "mzq");
  REQUIRE(image.has_value());
  CHECK(image->format == QuickDiskImage::Format::kMzq);
  BlockReader reader;
  reader.qd.drive().insert(*image);
  reader.out(3, 0x05);
  reader.out(3, 0x80);
  std::vector<std::uint8_t> bytes;
  bool crc_ok = false;
  REQUIRE(reader.read_block(bytes, 2, crc_ok));
  CHECK(crc_ok);
  // The file's header block: the mark, type 0, a 64-byte length, the 64 bytes.
  REQUIRE(reader.read_block(bytes, 68, crc_ok));
  CHECK(bytes[1] == 0x00);
  CHECK(bytes[2] == 0x40);
  CHECK(crc_ok);
  // It writes back as a .qdf.
  CHECK(quick_disk_extension(*image) == "qdf");
}

TEST_CASE("Quick Disk: an .mzq of many blocks gets shorter gaps, and one too large is refused", "[quickdisk]") {
  const auto image_of = [](int blocks, int length) {
    std::vector<std::uint8_t> mzq = {0x00, 0x16, 0x16, 0xA5, static_cast<std::uint8_t>(blocks), 'C', 'R', 'C'};
    for (int block = 0; block < blocks; ++block) {
      mzq.insert(mzq.end(), {0x00, 0x16, 0x16, 0xA5, 0x05, static_cast<std::uint8_t>(length),
                             static_cast<std::uint8_t>(length >> 8)});
      mzq.insert(mzq.end(), static_cast<std::size_t>(length), static_cast<std::uint8_t>(0x40 + block));
      mzq.insert(mzq.end(), {'C', 'R', 'C'});
    }
    return mzq;
  };
  const auto image = read_quick_disk(image_of(13, 4'000), "mzq"); // 13 gaps of 2,800 would not fit
  REQUIRE(image.has_value());
  BlockReader reader;
  reader.qd.drive().insert(*image);
  reader.out(3, 0x05);
  reader.out(3, 0x80);
  std::vector<std::uint8_t> bytes;
  bool crc_ok = false;
  REQUIRE(reader.read_block(bytes, 2, crc_ok));
  for (int block = 0; block < 13; ++block) {
    CAPTURE(block);
    REQUIRE(reader.read_block(bytes, 4'004, crc_ok));
    CHECK(crc_ok);
    CHECK(bytes[4] == 0x40 + block);
  }
  CHECK_FALSE(read_quick_disk(image_of(20, 4'000), "mzq").has_value());
}
