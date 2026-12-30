// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::AtaDevice;
using vitrine::devices::AtaImage;
using Block = AtaDevice::Block;

namespace {

// A raw image whose every sector holds its LBA's low byte, then 1, 2, 3...
std::vector<std::uint8_t> raw_image(std::uint32_t sectors) {
  std::vector<std::uint8_t> bytes(std::size_t{sectors} * 512);
  for (std::uint32_t s = 0; s < sectors; ++s) {
    for (std::size_t i = 0; i < 512; ++i) {
      bytes[std::size_t{s} * 512 + i] = static_cast<std::uint8_t>(i == 0 ? s : i);
    }
  }
  return bytes;
}

// An HDF 1.1 of that image, with IDENTIFY data giving 4 cylinders, 2 heads and 16 sectors a track.
std::vector<std::uint8_t> hdf_image(std::uint32_t sectors) {
  std::vector<std::uint8_t> out = {'R', 'S', '-', 'I', 'D', 'E', 0x1A, 0x11, 0x00, 0x16, 0x02};
  out.resize(0x216, 0);
  out[0x16 + 2] = 4;   // word 1: cylinders
  out[0x16 + 6] = 2;   // word 3: heads
  out[0x16 + 12] = 16; // word 6: sectors a track
  const auto raw = raw_image(sectors);
  out.insert(out.end(), raw.begin(), raw.end());
  return out;
}

void lba(AtaDevice& d, std::uint32_t sector, std::uint8_t count) {
  d.write(Block::Command, 2, count);
  d.write(Block::Command, 3, static_cast<std::uint8_t>(sector));
  d.write(Block::Command, 4, static_cast<std::uint8_t>(sector >> 8));
  d.write(Block::Command, 5, static_cast<std::uint8_t>(sector >> 16));
  d.write(Block::Command, 6, static_cast<std::uint8_t>(0xE0 | ((sector >> 24) & 0x0F)));
}

void eight_bit(AtaDevice& d) {
  d.write(Block::Command, 1, 0x01);
  d.write(Block::Command, 7, 0xEF);
}

}  // namespace

TEST_CASE("ATA: an HDF's geometry comes from its IDENTIFY data", "[ata]") {
  auto img = AtaImage::open(hdf_image(128));
  REQUIRE(img);
  CHECK(img->sectors() == 128);
  CHECK(img->cylinders() == 4);
  CHECK(img->heads() == 2);
  CHECK(img->sectors_per_track() == 16);
  std::array<std::uint8_t, 512> s{};
  REQUIRE(img->read(5, s));
  CHECK(s[0] == 5);
  CHECK(s[1] == 1);
  CHECK_FALSE(img->read(128, s));
}

TEST_CASE("ATA: a raw image gets a geometry and IDENTIFY data", "[ata]") {
  auto img = AtaImage::open(raw_image(2048));
  REQUIRE(img);
  CHECK(img->sectors() == 2048);
  CHECK(std::uint32_t{img->cylinders()} * img->heads() * img->sectors_per_track() <= 2048);
  CHECK(img->heads() == 2);
  CHECK(img->sectors_per_track() == 32);
  CHECK(img->cylinders() == 32);
  std::string error;
  CHECK_FALSE(AtaImage::open(std::vector<std::uint8_t>(1000), &error));
  CHECK_FALSE(error.empty());
}

TEST_CASE("ATA: IDENTIFY and LBA reads in 8-bit and 16-bit transfers", "[ata]") {
  auto img = AtaImage::open(raw_image(2048));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  CHECK((d.read(Block::Command, 7) & 0x40) != 0);  // ready
  d.write(Block::Command, 6, 0xE0);
  d.write(Block::Command, 7, 0xEC);
  CHECK((d.read(Block::Command, 7) & 0x08) != 0);  // DRQ
  const auto w0 = d.read(Block::Command, 0);
  CHECK(w0 == 0x848A);
  for (int i = 1; i < 256; ++i) {
    d.read(Block::Command, 0);
  }
  CHECK((d.read(Block::Command, 7) & 0x08) == 0);

  eight_bit(d);
  lba(d, 300, 2);
  d.write(Block::Command, 7, 0x20);
  CHECK(d.read(Block::Command, 0) == (300 & 0xFF));
  CHECK(d.read(Block::Command, 0) == 1);
  for (int i = 2; i < 512; ++i) {
    d.read(Block::Command, 0);
  }
  CHECK(d.read(Block::Command, 0) == (301 & 0xFF));  // the second sector follows
  CHECK(d.read(Block::Command, 4) == 1);              // (LBA 301: &2D, cylinder low 1)
  CHECK(d.read(Block::Command, 3) == 0x2D);
}

TEST_CASE("ATA: CHS addressing and a write go to the overlay, not the image", "[ata]") {
  const auto original = hdf_image(128);
  auto img = AtaImage::open(original);
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  eight_bit(d);
  // cylinder 1, head 1, sector 3: LBA (1 * 2 + 1) * 16 + 2 = 50
  d.write(Block::Command, 2, 1);
  d.write(Block::Command, 3, 3);
  d.write(Block::Command, 4, 1);
  d.write(Block::Command, 5, 0);
  d.write(Block::Command, 6, 0xA1);
  d.write(Block::Command, 7, 0x30);
  CHECK((d.read(Block::Command, 7) & 0x08) != 0);
  for (int i = 0; i < 512; ++i) {
    d.write(Block::Command, 0, static_cast<std::uint8_t>(0xFF - (i & 0xFF)));
  }
  CHECK((d.read(Block::Command, 7) & 0x09) == 0);  // done, no error
  std::array<std::uint8_t, 512> s{};
  REQUIRE(img->read(50, s));
  CHECK(s[0] == 0xFF);
  CHECK(s[511] == 0x00);
  CHECK(img->written_sectors() == 1);
  const auto saved = img->contents();
  CHECK(saved[0x216 + 50 * 512] == 0xFF);
  CHECK(saved.size() == original.size());

  // past the end: an error
  lba(d, 128, 1);
  d.write(Block::Command, 7, 0x20);
  CHECK((d.read(Block::Command, 7) & 0x01) != 0);
}

TEST_CASE("ATA: the overlay and the device's registers survive a state round trip", "[ata]") {
  auto img = AtaImage::open(raw_image(256));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  eight_bit(d);
  lba(d, 7, 1);
  d.write(Block::Command, 7, 0x30);
  for (int i = 0; i < 512; ++i) {
    d.write(Block::Command, 0, 0x5A);
  }
  lba(d, 9, 1);
  d.write(Block::Command, 7, 0x20);
  d.read(Block::Command, 0);  // one byte into a read
  std::vector<std::byte> blob;
  {
    auto ar = vitrine::emu::StateArchive::writer(blob);
    img->sync_state(ar);
    d.sync_state(ar);
  }
  auto img2 = AtaImage::open(raw_image(256));
  REQUIRE(img2);
  AtaDevice d2;
  d2.attach(&*img2);
  {
    auto ar = vitrine::emu::StateArchive::reader(blob);
    img2->sync_state(ar);
    d2.sync_state(ar);
    ar.finish();
  }
  std::array<std::uint8_t, 512> s{};
  REQUIRE(img2->read(7, s));
  CHECK(s[0] == 0x5A);
  CHECK(d2.read(Block::Command, 0) == 1);  // the read goes on where it was
}

TEST_CASE("ATA: reset restores its signature and hard reset drops 8-bit default", "[ata]") {
  auto img = AtaImage::open(raw_image(2048));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  CHECK(d.read(Block::Command, 2) == 1);
  CHECK(d.read(Block::Command, 3) == 1);
  CHECK(d.read(Block::Command, 4) == 0);
  CHECK(d.read(Block::Command, 5) == 0);
  CHECK(d.read(Block::Command, 7) == (0x40 | 0x10));

  eight_bit(d);
  d.write(Block::Command, 1, 0x66);
  d.write(Block::Command, 7, 0xEF);
  d.write(Block::Control, 6, 0x04); // the 16-bit host form is cleared by a soft reset
  d.write(Block::Control, 6, 0);
  lba(d, 300, 1);
  d.write(Block::Command, 7, 0x20);
  CHECK(d.read(Block::Command, 0) == 0x2C); // 300 is &12C, and one 8-bit byte is moved
  // A hard reset clears both the current 8-bit feature and its saved value.
  d.reset(false);
  lba(d, 300, 1);
  d.write(Block::Command, 7, 0x20);
  CHECK(d.read(Block::Command, 0) == 0x012C); // the 16-bit read pairs byte 1 with byte 0
  CHECK(d.read(Block::Command, 1) == 0);
}

TEST_CASE("ATA: an unknown command aborts and sets DRQ clear", "[ata]") {
  auto img = AtaImage::open(raw_image(2048));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  d.write(Block::Command, 7, 0xAB);
  CHECK((d.read(Block::Command, 7) & 0x09) == 0x01); // ERR is set and DRQ is not
  CHECK(d.read(Block::Command, 1) == 0x04);          // ABRT
}

TEST_CASE("ATA: READ VERIFY stops at the end of the image", "[ata]") {
  auto img = AtaImage::open(raw_image(16));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  lba(d, 15, 1);
  d.write(Block::Command, 7, 0x40);
  CHECK((d.read(Block::Command, 7) & 0x09) == 0); // a verify has no data request
  lba(d, 16, 1);
  d.write(Block::Command, 7, 0x40);
  CHECK((d.read(Block::Command, 7) & 0x09) == 0x01);
  CHECK(d.read(Block::Command, 1) == 0x10); // IDNF means the sector address is not found
}

TEST_CASE("ATA: CHS addressing crosses a sector and head boundary", "[ata]") {
  auto img = AtaImage::open(hdf_image(128));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  eight_bit(d);
  d.write(Block::Command, 2, 2);
  d.write(Block::Command, 3, 16);
  d.write(Block::Command, 4, 0);
  d.write(Block::Command, 5, 0);
  d.write(Block::Command, 6, 0xA1);
  d.write(Block::Command, 7, 0x20);
  CHECK(d.read(Block::Command, 0) == 31); // LBA 31 is cylinder 0, head 1, sector 16
  for (int i = 1; i < 512; ++i) {
    d.read(Block::Command, 0);
  }
  CHECK(d.read(Block::Command, 0) == 32); // the next sector is LBA 32: cylinder 1, head 0, sector 1
  CHECK(d.read(Block::Command, 3) == 1);
  CHECK(d.read(Block::Command, 4) == 1);
  CHECK(d.read(Block::Command, 5) == 0);
  CHECK(d.read(Block::Command, 6) == 0xA0); // head 0 and the register's fixed &A0 bits
}

TEST_CASE("ATA: a write half-way through a sector resumes from state", "[ata]") {
  auto img = AtaImage::open(raw_image(256));
  REQUIRE(img);
  AtaDevice d;
  d.attach(&*img);
  eight_bit(d);
  lba(d, 7, 1);
  d.write(Block::Command, 7, 0x30);
  for (int i = 0; i < 137; ++i) {
    d.write(Block::Command, 0, static_cast<std::uint8_t>(i));
  }

  std::vector<std::byte> blob;
  auto ar = vitrine::emu::StateArchive::writer(blob);
  img->sync_state(ar);
  d.sync_state(ar);

  auto img2 = AtaImage::open(raw_image(256));
  REQUIRE(img2);
  AtaDevice d2;
  d2.attach(&*img2);
  auto restore = vitrine::emu::StateArchive::reader(blob);
  img2->sync_state(restore);
  d2.sync_state(restore);
  restore.finish();

  for (int i = 137; i < 512; ++i) {
    d.write(Block::Command, 0, static_cast<std::uint8_t>(i));
    d2.write(Block::Command, 0, static_cast<std::uint8_t>(i));
  }
  std::array<std::uint8_t, 512> first{}, second{};
  REQUIRE(img->read(7, first));
  REQUIRE(img2->read(7, second));
  CHECK(first == second);
  CHECK(first[136] == 136);
  CHECK(first[137] == 137);
  CHECK(first[511] == 255);
}
