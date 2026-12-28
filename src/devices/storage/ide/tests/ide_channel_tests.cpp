// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ide/ide_channel.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kHz = 1'000'000;

class TestDisk final : public IdeDisk {
public:
  int cylinders() const override { return 100; }
  int heads() const override { return 8; }
  int sectors() const override { return 17; }
  void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) override {
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(block * kSector), kSector, data.begin());
  }
  void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) override {
    std::ranges::copy(data, bytes.begin() + static_cast<std::ptrdiff_t>(block * kSector));
  }
  std::vector<std::uint8_t> bytes = [] {
    std::vector<std::uint8_t> result(100 * 8 * 17 * kSector);
    for (std::size_t i = 0; i < result.size(); ++i) {
      result[i] = static_cast<std::uint8_t>(i / kSector + i);
    }
    return result;
  }();
};

struct Bench {
  IdeChannel ide{kHz};
  std::int64_t clock = 0;

  void start() {
    ide.reset(clock);
    CHECK((ide.read(7) & IdeChannel::kBusy) != 0);
    wait();
  }
  // Until the drive has finished what it is doing.
  void wait() {
    for (int i = 0; i < 10 && ide.next_event() != INT64_MAX; ++i) {
      clock = std::max(clock, ide.next_event());
      ide.run_to(clock);
    }
  }
  void registers(int count, int sector, int cylinder, int device) {
    ide.write(6, static_cast<std::uint8_t>(device), clock);
    ide.write(2, static_cast<std::uint8_t>(count), clock);
    ide.write(3, static_cast<std::uint8_t>(sector), clock);
    ide.write(4, static_cast<std::uint8_t>(cylinder), clock);
    ide.write(5, static_cast<std::uint8_t>(cylinder >> 8), clock);
  }
  void command(int value) {
    ide.write(7, static_cast<std::uint8_t>(value), clock);
    wait();
  }
  std::vector<std::uint8_t> take(int bytes) {
    std::vector<std::uint8_t> result;
    for (int i = 0; i < bytes; i += 2) {
      const int word = ide.read_data(clock);
      result.push_back(static_cast<std::uint8_t>(word));
      result.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    wait();
    return result;
  }
  void packet(std::initializer_list<int> bytes, int limit = 0xFFFE) {
    registers(0, 0, limit, 0xA0);
    command(0xA0);
    REQUIRE((ide.read(7) & IdeChannel::kDataRequest) != 0);
    REQUIRE(ide.read(2) == 1);
    std::array<std::uint8_t, 12> packet{};
    std::ranges::copy(bytes, packet.begin());
    for (std::size_t i = 0; i < packet.size(); i += 2) {
      ide.write_data(static_cast<std::uint16_t>(packet[i] | packet[i + 1] << 8), clock);
    }
    wait();
  }
  int byte_count() { return ide.read(4) | ide.read(5) << 8; }
};

// Two data tracks' worth of numbered sectors.
optical::CdImage test_disc() {
  std::vector<std::uint8_t> iso(100 * optical::kDataSectorBytes);
  for (std::size_t i = 0; i < iso.size(); ++i) {
    iso[i] = static_cast<std::uint8_t>(i / optical::kDataSectorBytes);
  }
  return optical::CdImage::from_iso(std::move(iso));
}

} // namespace

TEST_CASE("An IDE disk reads and writes by cylinder, head and sector", "[devices][ide]") {
  TestDisk disk;
  Bench bench;
  bench.ide.connect_disk(0, &disk);
  bench.start();
  CHECK(bench.ide.read(7) == 0x50);
  CHECK(bench.byte_count() == 0);

  // Cylinder 3, head 2, sectors 17 and the next head's first.
  bench.registers(2, 17, 3, 0xA2);
  bench.ide.write(7, 0x20, bench.clock);
  CHECK(bench.ide.alternate_status() == IdeChannel::kBusy);
  CHECK_FALSE(bench.ide.interrupt());
  bench.wait();
  const std::size_t block = (3 * 8 + 2) * 17 + 16;
  for (std::size_t i = 0; i < 2; ++i) {
    CHECK(bench.ide.interrupt());
    CHECK(bench.ide.read(7) == 0x58);
    CHECK_FALSE(bench.ide.interrupt());
    const auto data = bench.take(512);
    CHECK(std::ranges::equal(data, std::span(disk.bytes).subspan((block + i) * 512, 512)));
  }
  CHECK(bench.ide.read(7) == 0x50);
  CHECK(bench.ide.read(3) == 1);
  CHECK(bench.ide.read(6) == 0xA3);

  bench.registers(1, 5, 99, 0xA7);
  bench.command(0x30);
  CHECK_FALSE(bench.ide.interrupt());
  for (int i = 0; i < 256; ++i) {
    bench.ide.write_data(static_cast<std::uint16_t>(0x5A00 | i), bench.clock);
  }
  bench.wait();
  CHECK(bench.ide.interrupt());
  CHECK(bench.ide.read(7) == 0x50);
  const std::size_t written = ((99 * 8 + 7) * 17 + 4) * 512;
  CHECK(disk.bytes[written + 2] == 1);
  CHECK(disk.bytes[written + 3] == 0x5A);

  bench.registers(1, 18, 0, 0xA0);
  bench.command(0x20);
  CHECK(bench.ide.read(7) == 0x51);
  CHECK(bench.ide.read(1) == 0x10);
}

TEST_CASE("An IDE disk takes another shape, and reads several sectors to an interrupt", "[devices][ide]") {
  TestDisk disk;
  Bench bench;
  bench.ide.connect_disk(0, &disk);
  bench.start();
  bench.registers(34, 0, 0, 0xA3);
  bench.command(0x91);
  bench.registers(4, 0, 0, 0xA0);
  bench.command(0xC6);
  bench.registers(6, 1, 2, 0xA1); // (2 * 4 + 1) * 34
  bench.command(0xC4);
  auto data = bench.take(4 * 512);
  CHECK(bench.ide.interrupt());
  const auto rest = bench.take(2 * 512);
  data.insert(data.end(), rest.begin(), rest.end());
  CHECK(std::ranges::equal(data, std::span(disk.bytes).subspan(306 * 512, 6 * 512)));
  CHECK((bench.ide.read(7) & IdeChannel::kDataRequest) == 0);

  bench.command(0xEC);
  const auto identity = bench.take(512);
  CHECK(identity[2] == 100);
  CHECK(identity[6] == 8);
  CHECK(identity[12] == 17);
  CHECK(identity[110] == 4);
  CHECK(identity[112] == 34);

  // Nothing is there to be drive 1.
  bench.registers(1, 1, 0, 0xB0);
  CHECK(bench.ide.read(7) == 0);
  bench.command(0xEC);
  CHECK_FALSE(bench.ide.interrupt());
}

TEST_CASE("An IDE disk keeps its block size and shape through a software reset", "[devices][ide]") {
  TestDisk disk;
  Bench bench;
  bench.ide.connect_disk(0, &disk);
  bench.start();
  const auto software_reset = [&] {
    bench.ide.write_control(0x06, bench.clock);
    bench.ide.write_control(0x00, bench.clock);
    bench.wait();
  };
  bench.registers(4, 0, 0, 0xA0);
  bench.command(0xC6);
  bench.registers(34, 0, 0, 0xA3);
  bench.command(0x91);
  software_reset();
  bench.registers(4, 1, 1, 0xA0); // 4 * 34 blocks in
  bench.command(0xC4);
  // All four sectors, without waiting for a second request.
  std::vector<std::uint8_t> block;
  for (int i = 0; i < 4 * 256; ++i) {
    const int word = bench.ide.read_data(bench.clock);
    block.push_back(static_cast<std::uint8_t>(word));
    block.push_back(static_cast<std::uint8_t>(word >> 8));
  }
  bench.wait();
  CHECK(std::ranges::equal(block, std::span(disk.bytes).subspan(136 * 512, 4 * 512)));

  // SET FEATURES CCh asks for the defaults instead: one sector to a block, and the disk's own shape.
  bench.ide.write(1, 0xCC, bench.clock);
  bench.command(0xEF);
  software_reset();
  bench.command(0xEC);
  const auto identity = bench.take(512);
  CHECK(identity[118] == 1);
  CHECK(identity[110] == 8);
  CHECK(identity[112] == 17);
}

TEST_CASE("An ATAPI drive says what it is and reads its disc", "[devices][ide]") {
  const auto disc = test_disc();
  Bench bench;
  bench.ide.connect_cd(0, true);
  bench.start();
  CHECK(bench.byte_count() == 0xEB14);
  bench.command(0xEC);
  CHECK(bench.ide.read(7) == 0x51);
  CHECK(bench.ide.read(1) == 0x04);
  bench.command(0xA1);
  CHECK(bench.take(512)[1] == 0x85);

  bench.packet({0x00});
  CHECK(bench.ide.read(7) == 0x51);
  CHECK(bench.ide.read(1) == 0x20); // not ready
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.byte_count() == 18);
  CHECK(bench.take(18)[12] == 0x3A);
  CHECK(bench.ide.read(7) == 0x50);

  bench.ide.set_disc(0, &disc);
  bench.packet({0x00});
  CHECK(bench.ide.read(1) == 0x60); // the disc has changed
  bench.packet({0x00});
  CHECK(bench.ide.read(7) == 0x50);

  // Two sectors in pieces of 1024 bytes.
  bench.packet({0x28, 0, 0, 0, 0, 7, 0, 0, 2}, 1024);
  for (int piece = 0; piece < 4; ++piece) {
    CHECK(bench.ide.interrupt());
    CHECK(bench.ide.read(2) == 2);
    CHECK(bench.byte_count() == 1024);
    CHECK(bench.take(1024)[1023] == 7 + piece / 2);
  }
  CHECK(bench.ide.read(2) == 3);
  CHECK(bench.ide.read(7) == 0x50);

  bench.packet({0x28, 0, 0, 0, 0, 99, 0, 0, 2});
  CHECK(bench.ide.read(1) == 0x54);
  bench.packet({0x43, 2, 0, 0, 0, 0, 0, 0, 100});
  const auto toc = bench.take(bench.byte_count());
  REQUIRE(toc.size() == 20);
  CHECK(toc[6] == 1);
  CHECK(toc[10] == 2); // 00:02:00
  CHECK(toc[14] == 0xAA);
  CHECK(toc[18] == 3);
  CHECK(toc[19] == 25);
}

TEST_CASE("An ATAPI drive takes longer to reach a sector further off", "[devices][ide]") {
  const auto disc = test_disc();
  Bench bench;
  bench.ide.connect_cd(0, true);
  bench.start();
  bench.ide.set_disc(0, &disc);
  bench.packet({0x00});
  const auto read = [&](int block) {
    const std::int64_t start = bench.clock;
    bench.packet({0x28, 0, 0, 0, 0, block, 0, 0, 1});
    const std::int64_t taken = bench.clock - start;
    CHECK(bench.take(optical::kDataSectorBytes)[0] == block);
    return static_cast<double>(taken) / static_cast<double>(kHz);
  };
  read(10);
  CHECK(read(12) < 0.03);
  const double back = read(2);
  const double across = read(99);
  CHECK(back > 0.06);
  CHECK(across > back);
}

TEST_CASE("An ATAPI drive plays audio and says where it is", "[devices][ide]") {
  std::vector<std::uint8_t> audio(10 * optical::kRawSectorBytes);
  for (std::size_t i = 0; i < audio.size(); i += 4) {
    audio[i] = static_cast<std::uint8_t>(i / optical::kRawSectorBytes + 1);
    audio[i + 3] = 1;
  }
  const auto disc = optical::CdImage::from_cue("FILE \"a.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n",
                                               [&](std::string_view) { return std::optional(audio); });
  Bench bench;
  bench.ide.connect_cd(0, true);
  bench.start();
  bench.ide.set_disc(0, &disc);
  bench.packet({0x00});
  bench.packet({0x47, 0, 0, 0, 2, 4, 0, 2, 6}); // 00:02:04 to 00:02:06
  CHECK(bench.ide.read(7) == 0x50);
  AtapiCd& cd = bench.ide.cd(0);
  CHECK(cd.next_sample() == std::array<std::int16_t, 2>{5, 256});
  for (int i = 1; i < 588; ++i) {
    cd.next_sample();
  }
  CHECK(cd.next_sample()[0] == 6);
  bench.packet({0x42, 2, 0x40, 1, 0, 0, 0, 0, 16});
  auto position = bench.take(16);
  CHECK(position[1] == 0x11);
  CHECK(position[11] == 5);
  bench.packet({0x4B, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK(cd.next_sample()[0] == 0);
  bench.packet({0x4B, 0, 0, 0, 0, 0, 0, 0, 1});
  for (int i = 1; i < 588; ++i) {
    CHECK(cd.next_sample()[0] == 6);
  }
  CHECK_FALSE(cd.playing());
  bench.packet({0x42, 2, 0x40, 1, 0, 0, 0, 0, 16});
  position = bench.take(16);
  CHECK(position[1] == 0x13);
}

TEST_CASE("An IDE reset and missing drive expose the ATA signatures", "[devices][ide]") {
  TestDisk disk;
  Bench bench;
  bench.ide.connect_disk(0, &disk);
  bench.start();
  // The reset signature is count 1, sector 1 and a zero cylinder.
  CHECK(bench.ide.read(2) == 1);
  CHECK(bench.ide.read(3) == 1);
  CHECK(bench.byte_count() == 0);
  CHECK(bench.ide.read(6) == 0xA0);

  Bench cd;
  cd.ide.connect_cd(0, true);
  cd.start();
  // The signature 14/EB identifies an ATAPI CD-ROM rather than an ATA disk.
  CHECK(cd.byte_count() == 0xEB14);
  cd.ide.write(6, 0xB0, cd.clock);
  CHECK(cd.ide.read(7) == 0);
  CHECK(cd.ide.alternate_status() == 0);
}

TEST_CASE("An IDE read fails at sector zero and at an invalid LBA end", "[devices][ide]") {
  SECTION("sector zero in CHS is invalid") {
    TestDisk disk;
    Bench bench;
    bench.ide.connect_disk(0, &disk);
    bench.start();
    bench.registers(1, 0, 0, 0xA0);
    bench.command(0x20);
    // Sector 0 is below CHS sector 1. The ATA abort address error is bit 4.
    CHECK(bench.ide.read(7) == 0x51);
    CHECK(bench.ide.read(1) == 0x10);
    CHECK_FALSE(bench.ide.interrupt());
  }

  SECTION("an LBA at the disk end is out of range") {
    TestDisk disk;
    Bench bench;
    bench.ide.connect_disk(0, &disk);
    bench.start();
    bench.registers(1, 1, 0, 0xEF);
    bench.command(0x20);
    CHECK(bench.ide.read(7) == 0x51);
    CHECK(bench.ide.read(1) == 0x10);
  }
}

TEST_CASE("An IDE read transfer continues identically after a savestate", "[devices][ide]") {
  TestDisk disk;
  Bench first;
  first.ide.connect_disk(0, &disk);
  first.start();
  first.registers(2, 1, 0, 0xA0);
  first.command(0x20);
  const auto original_block = first.take(512);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  first.ide.sync_state(writer);
  writer.finish();

  IdeChannel restored{kHz};
  restored.connect_disk(0, &disk);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  restored.sync_state(reader);
  reader.finish();

  const auto take_from = [&](IdeChannel& channel) {
    std::vector<std::uint8_t> result;
    for (int i = 0; i < 512; i += 2) {
      const int word = channel.read_data(first.clock);
      result.push_back(static_cast<std::uint8_t>(word));
      result.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    return result;
  };

  const auto first_rest = take_from(first.ide);
  const auto restored_rest = take_from(restored);
  // The saved position is 512 bytes into a 1024-byte two-sector transfer.
  CHECK(first_rest.size() == 512);
  CHECK(restored_rest == first_rest);
  CHECK(std::ranges::equal(original_block, std::span(disk.bytes).subspan(0, 512)));
  CHECK(std::ranges::equal(restored_rest, std::span(disk.bytes).subspan(512, 512)));
}

} // namespace vitrine::devices
