// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/controllers/mb89352/mb89352.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using namespace vitrine;
using devices::Mb89352;
using devices::ScsiDisk;

namespace {

struct Medium final : devices::ScsiMedium {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(64 * kBlock);
  std::uint32_t blocks() const override { return 64; }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override {
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(block * kBlock), kBlock, data.begin());
  }
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override {
    std::ranges::copy(data, bytes.begin() + static_cast<std::ptrdiff_t>(block * kBlock));
  }
};

struct Rig {
  Medium medium;
  ScsiDisk disk{0, 100, 4};
  Mb89352 spc{disk};
  std::int64_t clock = 0;
  bool fitted = true;

  Rig() {
    disk.reset();
    spc.reset();
    write(1, 0x10); // out of reset, arbitration on
  }
  devices::ScsiMedium* loaded() { return fitted ? &medium : nullptr; }
  int read(int reg) { return spc.read(reg, clock, loaded()); }
  void write(int reg, int value) { spc.write(reg, static_cast<std::uint8_t>(value), clock, loaded()); }
  void run(int clocks) {
    clock += clocks;
    spc.run_to(clock, loaded());
  }
  // INTS once it is not zero, cleared.
  int wait_interrupt() {
    for (int i = 0; i < 100000 && read(4) == 0; ++i) {
      run(1);
    }
    const int value = read(4);
    write(4, value);
    return value;
  }
  void count(int value) {
    write(12, value >> 16);
    write(13, value >> 8);
    write(14, value);
  }
  void select() {
    count(0x0400);
    write(11, 0x81);
    write(2, 0x20);
    REQUIRE(wait_interrupt() == 0x10);
  }
  void wait_request() {
    for (int i = 0; i < 100000 && (read(5) & 0x80) == 0; ++i) {
      run(1);
    }
    REQUIRE((read(5) & 0x80) != 0);
  }
  void send(int phase, const std::vector<int>& bytes) {
    wait_request();
    write(8, phase);
    count(static_cast<int>(bytes.size()));
    write(2, 0x84);
    for (const int byte : bytes) {
      write(10, byte);
      run(10);
    }
    REQUIRE(wait_interrupt() == 0x10);
  }
  std::vector<int> receive(int phase, int size) {
    wait_request();
    write(8, phase);
    count(size);
    write(2, 0x84);
    std::vector<int> bytes;
    while (static_cast<int>(bytes.size()) < size) {
      run(1);
      if ((read(6) & 1) == 0) {
        bytes.push_back(read(10));
      }
    }
    REQUIRE(wait_interrupt() == 0x10);
    return bytes;
  }
  int finish() {
    const int status = receive(3, 1)[0];
    CHECK(receive(7, 1)[0] == 0);
    CHECK((read(5) & 0x40) != 0); // the message is not accepted until the program negates ACK
    write(2, 0xC0);
    CHECK(wait_interrupt() == 0x20);
    CHECK((read(6) & 0x80) == 0);
    return status;
  }
};

} // namespace

TEST_CASE("MB89352: a selection nothing answers times out", "[mb89352]") {
  Rig rig;
  rig.fitted = false;
  rig.count(0x0400);
  rig.write(11, 0x81);
  rig.write(2, 0x20);
  CHECK((rig.read(6) & 0x20) != 0);
  const std::int64_t start = rig.clock;
  CHECK(rig.wait_interrupt() == 0x04);
  CHECK(rig.clock - start > 2000);
  CHECK(rig.clock - start < 2300);
  CHECK((rig.read(6) & 0xA0) == 0);
}

TEST_CASE("MB89352: a disk answers INQUIRY by program transfer", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.send(2, {0x12, 0, 0, 0, 36, 0});
  const auto identity = rig.receive(1, 36);
  CHECK(identity[0] == 0);
  CHECK(identity[8] == 'V');
  CHECK(rig.finish() == 0);
}

TEST_CASE("MB89352: blocks written and read by DMA are the same", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.send(2, {0x0A, 0, 0, 5, 2, 0});
  rig.wait_request();
  rig.write(8, 0);
  rig.count(1024);
  rig.write(2, 0x80);
  for (int sent = 0; sent < 1024;) {
    rig.run(1);
    if (rig.spc.data_request()) {
      rig.write(10, sent * 7 & 0xFF);
      ++sent;
    }
  }
  CHECK(rig.wait_interrupt() == 0x10);
  CHECK(rig.finish() == 0);
  CHECK(rig.medium.bytes[5 * 512 + 3] == 21);
  CHECK(rig.medium.bytes[6 * 512 + 511] == (1023 * 7 & 0xFF));

  rig.select();
  rig.send(2, {0x28, 0, 0, 0, 0, 5, 0, 0, 2, 0});
  rig.wait_request();
  rig.write(8, 1);
  rig.count(1024);
  rig.write(2, 0x80);
  int wrong = 0;
  for (int got = 0; got < 1024;) {
    rig.run(1);
    if (rig.spc.data_request()) {
      wrong += rig.read(10) != (got * 7 & 0xFF) ? 1 : 0;
      ++got;
    }
  }
  CHECK(wrong == 0);
  CHECK(rig.wait_interrupt() == 0x10);
  CHECK(rig.finish() == 0);
}

TEST_CASE("MB89352: a transfer in the wrong phase asks for service", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.wait_request();
  rig.write(8, 1);
  rig.count(6);
  rig.write(2, 0x84);
  CHECK(rig.wait_interrupt() == 0x08);
  CHECK((rig.read(6) & 0x20) == 0);
}

TEST_CASE("SCSI disk: a block past the end is refused, and REQUEST SENSE says why", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.send(2, {0x08, 0, 0, 64, 1, 0});
  CHECK(rig.finish() == 2);
  rig.select();
  rig.send(2, {0x03, 0, 0, 0, 18, 0});
  const auto sense = rig.receive(1, 18);
  CHECK(sense[2] == 5);
  CHECK(sense[12] == 0x21);
  CHECK(rig.finish() == 0);
}

TEST_CASE("MB89352: a state taken in a transfer goes on the same", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.send(2, {0x12, 0, 0, 0, 36, 0});
  rig.wait_request();
  rig.write(8, 1);
  rig.count(36);
  rig.write(2, 0x80);
  rig.run(40);
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  rig.spc.sync_state(writer);
  Rig other;
  auto reader = emu::StateArchive::reader(bytes);
  other.spc.sync_state(reader);
  other.clock = rig.clock;
  for (int i = 0; i < 400; ++i) {
    rig.run(1);
    other.run(1);
    REQUIRE(rig.spc.data_request() == other.spc.data_request());
    if (rig.spc.data_request()) {
      REQUIRE(rig.read(10) == other.read(10));
    }
  }
}

TEST_CASE("MB89352: reset values leave it disabled with an empty 24-bit counter", "[mb89352]") {
  Rig rig;
  rig.spc.reset();

  CHECK(rig.read(0) == 0x80); // BDID is ID 7, one-hot: 1 << 7
  CHECK(rig.read(1) == 0x80); // SCTL has disable set and interrupts off
  CHECK(rig.read(2) == 0);
  CHECK(rig.read(4) == 0);
  CHECK(rig.read(5) == 0);
  CHECK(rig.read(6) == 0x05); // count zero and FIFO empty
  CHECK(rig.read(7) == 0);
  CHECK(rig.read(8) == 0);
  CHECK(rig.read(12) == 0);
  CHECK(rig.read(13) == 0);
  CHECK(rig.read(14) == 0);
  CHECK_FALSE(rig.spc.irq());
}

TEST_CASE("MB89352: the transfer counter is three bytes and MBC is its low nibble", "[mb89352]") {
  Rig rig;
  rig.count(0x123456);

  CHECK(rig.read(12) == 0x12);
  CHECK(rig.read(13) == 0x34);
  CHECK(rig.read(14) == 0x56);
  CHECK(rig.read(9) == 0x06);       // MBC exposes the low four bits only
  CHECK((rig.read(6) & 0x04) == 0); // the 24-bit counter is not zero

  rig.write(12, 0xFF);
  rig.write(13, 0xFF);
  rig.write(14, 0xFF);
  CHECK(rig.read(12) == 0xFF);
  CHECK(rig.read(13) == 0xFF);
  CHECK(rig.read(14) == 0xFF);
  CHECK(rig.read(9) == 0x0F);
  CHECK((rig.read(6) & 0x04) == 0);
}

TEST_CASE("MB89352: the FIFO holds eight bytes and ignores a ninth", "[mb89352]") {
  Rig rig;
  for (int value = 1; value <= 8; ++value) {
    rig.write(10, value);
  }

  CHECK((rig.read(6) & 0x02) != 0); // FIFO full
  CHECK((rig.read(6) & 0x01) == 0);
  rig.write(10, 0x99);
  CHECK((rig.read(6) & 0x02) != 0);

  for (int value = 1; value <= 8; ++value) {
    CHECK(rig.read(10) == value);
  }
  CHECK((rig.read(6) & 0x01) != 0); // FIFO empty
  CHECK((rig.read(6) & 0x02) == 0);
}

TEST_CASE("MB89352: transfer without a connection starts no transfer", "[mb89352]") {
  Rig rig;
  rig.write(8, 1);
  rig.count(6);
  rig.write(2, 0x84); // transfer command, program transfer; no selection has connected

  CHECK(rig.read(4) == 0);
  CHECK((rig.read(6) & 0x10) == 0);
  CHECK((rig.read(6) & 0x20) == 0);
  CHECK(rig.read(12) == 0);
  CHECK(rig.read(13) == 0);
  CHECK(rig.read(14) == 6);
}

TEST_CASE("MB89352: a state midway in a DMA transfer continues with the same FIFO", "[mb89352]") {
  Rig rig;
  rig.select();
  rig.send(2, {0x12, 0, 0, 0, 36, 0});
  rig.wait_request();
  rig.write(8, 1);
  rig.count(36);
  rig.write(2, 0x80);
  rig.run(40);

  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  rig.spc.sync_state(writer);

  Rig other;
  auto reader = emu::StateArchive::reader(bytes);
  other.spc.sync_state(reader);
  other.clock = rig.clock;

  for (int i = 0; i < 400; ++i) {
    rig.run(1);
    other.run(1);
    REQUIRE(rig.spc.data_request() == other.spc.data_request());
    if (rig.spc.data_request()) {
      REQUIRE(rig.read(10) == other.read(10));
    }
  }
  CHECK(rig.read(6) == other.read(6));
  CHECK(rig.read(12) == other.read(12));
  CHECK(rig.read(13) == other.read(13));
  CHECK(rig.read(14) == other.read(14));
}
