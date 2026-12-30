// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

using namespace vitrine;
using devices::PolyMiniDisk;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::int64_t kClock = 1'843'200;
constexpr std::int64_t kByte = kClock * 8 / 125'000 + 1;
// The 8255's control port, bit by bit, as the ROM drives it
constexpr std::uint8_t kInterruptOn = 5, kMotorsOn = 7, kWriteOff = 8, kWriteOn = 9, kReadOn = 11, kOutwards = 12,
                       kInwards = 13, kStepOff = 14, kStepOn = 15;

Bytes numbered_image(std::size_t sectors) {
  Bytes image(sectors * PolyMiniDisk::kDataBytes);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at * 7 + at / 256);
  }
  return image;
}

struct Fixture {
  PolyMiniDisk disks{kClock};
  std::int64_t now = 0;

  explicit Fixture(const Bytes& image) {
    disks.reset(0);
    disks.drive(0).disk = std::make_shared<devices::HardSectorDisk>(devices::read_pm(image));
    disks.write_port(3, 0x86);
    // the 6852: two sync bytes of E6, eight bits, two bytes at a time
    for (const auto [control, value] : {std::pair{0x0B, 0x18}, {0x40, 0x0C}, {0x80, 0xE6}}) {
      disks.write_serial(false, static_cast<std::uint8_t>(control), now);
      disks.write_serial(true, static_cast<std::uint8_t>(value), now);
    }
    disks.write_serial(false, 0xC0, now);
    disks.write_port(0, 1);
    disks.write_port(3, kMotorsOn);
    disks.write_port(3, kInterruptOn);
  }

  int hole() {
    now = disks.next_hole();
    disks.pass_hole();
    return disks.read_port(1) & 0x0F;
  }
  void wait_for(int sector) {
    while (hole() != sector) {
    }
  }
  void step(bool inwards) {
    disks.write_port(3, inwards ? kInwards : kOutwards);
    disks.write_port(3, kStepOn);
    disks.write_port(3, kStepOff);
  }
  // Two bytes, once the chip has them; -1 if the sector ends first.
  int read_pair() {
    while ((disks.read_serial(false, now) & 1) == 0) {
      now += kByte / 4;
      if (now >= disks.next_hole()) {
        return -1;
      }
    }
    const int low = disks.read_serial(true, now);
    return low | disks.read_serial(true, now) << 8;
  }
  Bytes read_sector(int sector) {
    wait_for((sector + PolyMiniDisk::kSectors - 1) % PolyMiniDisk::kSectors);
    disks.write_serial(false, 0xCB, now);
    disks.write_serial(false, 0xC0, now);
    disks.write_port(3, kReadOn); // from the next hole on
    CHECK(hole() == sector);
    Bytes bytes;
    for (int pair = read_pair(); pair >= 0 && bytes.size() < 260; pair = read_pair()) {
      bytes.push_back(static_cast<std::uint8_t>(pair));
      bytes.push_back(static_cast<std::uint8_t>(pair >> 8));
    }
    return bytes;
  }
};

} // namespace

TEST_CASE("PolyMorphic's disk controller: a hole gives its sector and an interrupt until it is read", "[poly_mini]") {
  Fixture f(numbered_image(350));
  CHECK_FALSE(f.disks.interrupt());
  f.disks.pass_hole();
  CHECK(f.disks.interrupt());
  CHECK((f.disks.read_port(2) & 1) != 0);
  const int flags = f.disks.read_port(1);
  const int first = flags & 0x0F;
  CHECK((flags & 0x10) != 0); // track 0
  CHECK((flags & 0x20) == 0);
  CHECK_FALSE(f.disks.interrupt());
  CHECK((f.disks.read_port(2) & 1) == 0);
  CHECK(f.hole() == (first + 1) % 10);

  f.disks.drive(0).disk->write_protected = true;
  f.hole();
  CHECK((f.disks.read_port(1) & 0x20) != 0);

  // no holes without a disk
  f.disks.write_port(0, 2);
  f.disks.pass_hole();
  CHECK_FALSE(f.disks.interrupt());
}

TEST_CASE("PolyMorphic's disk controller: a sector as the ROM reads it", "[poly_mini]") {
  const auto image = numbered_image(350);
  Fixture f(image);
  for (int step = 0; step < 40; ++step) { // no further than the innermost track
    f.step(true);
  }
  CHECK(f.disks.drive(0).cylinder == 34);
  for (int step = 0; step < 22; ++step) {
    f.step(false);
  }
  const auto bytes = f.read_sector(7);
  REQUIRE(bytes.size() == 260);
  CHECK(bytes[0] == 0x87);
  CHECK(bytes[1] == 12);
  CHECK(std::equal(bytes.begin() + 2, bytes.end() - 2, image.begin() + 127 * 256));
  unsigned sum = 1;
  for (std::size_t at = 2; at < bytes.size(); at += 2) {
    sum += bytes[at] | bytes[at + 1] << 8;
  }
  CHECK((sum & 0xFFFF) == 0);
}

TEST_CASE("PolyMorphic's disk controller: what is written comes back, and in the image", "[poly_mini]") {
  auto image = numbered_image(20);
  Fixture f(image);
  f.step(true);
  f.wait_for(3);
  f.disks.write_port(3, kWriteOn);
  CHECK((f.disks.read_serial(false, f.now) & 2) == 0); // it takes nothing before the hole
  CHECK(f.hole() == 4);
  Bytes raw(10, 0);
  raw.insert(raw.end(), {0xE6, 0xE6, 0x84, 1});
  unsigned sum = 0;
  for (int at = 0; at < 256; ++at) {
    const auto byte = static_cast<std::uint8_t>(at ^ 0x5A);
    raw.push_back(byte);
    sum += at % 2 == 0 ? byte : byte * 256u;
    image[14 * 256 + static_cast<std::size_t>(at)] = byte;
  }
  raw.push_back(static_cast<std::uint8_t>(~sum));
  raw.push_back(static_cast<std::uint8_t>(~sum >> 8));
  for (std::size_t at = 0; at < raw.size(); at += 2) {
    while ((f.disks.read_serial(false, f.now) & 2) == 0) {
      f.now += kByte / 4;
    }
    f.disks.write_serial(true, raw[at], f.now);
    f.disks.write_serial(true, raw[at + 1], f.now);
  }
  f.disks.write_port(3, kWriteOff);
  CHECK(f.now < f.disks.next_hole());

  const auto back = f.read_sector(4);
  REQUIRE(back.size() == 260);
  CHECK(std::equal(back.begin() + 2, back.end() - 2, image.begin() + 14 * 256));
  CHECK(f.disks.drive(0).disk->has_writes());
  image.resize(std::size_t{350} * 256); // the image grows to a whole disk
  CHECK((devices::write_pm(*f.disks.drive(0).disk) == image));
}

TEST_CASE("PolyMorphic's disk images: whole sectors, and no more than the drive holds", "[poly_mini]") {
  CHECK_THROWS_AS(devices::read_pm(Bytes{}), devices::DiskFormatError);
  CHECK_THROWS_AS(devices::read_pm(Bytes(1000)), devices::DiskFormatError);
  CHECK_THROWS_AS(devices::read_pm(Bytes(std::size_t{351} * 256)), devices::DiskFormatError);
}

TEST_CASE("Media: the files of a PolyMorphic disk, and of its directories", "[media][poly_mini]") {
  Bytes disk(std::size_t{20} * 256);
  const auto put = [&](std::size_t at, const Bytes& bytes) {
    std::ranges::copy(bytes, disk.begin() + static_cast<std::ptrdiff_t>(at));
    return at + bytes.size();
  };
  put(1, {'P', 'O', 'L', 'Y', 0, 0, 0, 0, 3, 0, 0x3C, 0x28, 20});
  std::size_t at = put(15, {0x44, 'E', 'x', 'e', 'c', 'O', 'V', 4, 0, 2, 0, 0, 0x20, 0, 0x20});
  at = put(at, {0x83, 'O', 'L', 'D', 'T', 'X', 6, 0, 1, 0, 0, 0, 0, 0});
  put(at, {0x22, 'W', 'P', 'D', 'X', 8, 0, 4, 0, 1, 1, 1, 1});
  put(std::size_t{8} * 256 + 15, {0x01, 'A', 'T', 'X', 12, 0, 3, 0, 0, 0, 0, 0});
  disk[std::size_t{4} * 256] = 0x77;
  disk[std::size_t{12} * 256] = 0x99;

  const auto medium = media::open_medium(disk, "poly.pm");
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == "pm");
  REQUIRE(medium.volumes.size() == 1);
  REQUIRE(medium.volumes[0].files != nullptr);
  const auto& files = *medium.volumes[0].files;
  CHECK(files.label() == "POLY");
  const auto list = files.list();
  REQUIRE(list.size() == 2); // the deleted one isn't shown
  CHECK(list[0].name == "Exec.OV");
  CHECK(list[0].kind == "load &2000, start &2000");
  CHECK(list[0].attributes == "system");
  CHECK(list[0].size == 512);
  CHECK(files.read(list[0]).bytes.at(0) == 0x77);
  CHECK(list[1].folder);
  const auto inside = files.list(&list[1]);
  REQUIRE(inside.size() == 1);
  CHECK(inside[0].name == "A.TX");
  CHECK(files.read(inside[0]).bytes.at(0) == 0x99);
}
