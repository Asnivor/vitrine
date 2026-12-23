// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/controllers/wd33c93/wd33c93.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

using namespace vitrine;
using devices::ScsiChain;
using devices::Wd33c93;

namespace {

constexpr int kDisk = 2;
constexpr int kCdrom = 4;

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
  ScsiChain chain{1000, 7, 14'187'580};
  Wd33c93 chip{chain};
  std::int64_t clock = 0;

  Rig() {
    chain.set_disk(kDisk, &medium);
    chain.set_cdrom(kCdrom);
    chip.reset(0);
    CHECK(wait_interrupt() == 0x00);
    write(0x00, 0x0F); // ID 7 with the advanced features
    write(0x18, 0x00);
    CHECK(wait_interrupt() == 0x01);
    write(0x02, 0x02); // a selection's timeout
  }
  void write(int reg, int value) {
    chip.write_address(static_cast<std::uint8_t>(reg));
    chip.write(static_cast<std::uint8_t>(value), clock);
  }
  int read(int reg) {
    chip.write_address(static_cast<std::uint8_t>(reg));
    return chip.read(clock);
  }
  void run(std::int64_t clocks) {
    clock += clocks;
    chip.run_to(clock);
  }
  // The SCSI status once the chip interrupts.
  int wait_interrupt() {
    for (int i = 0; i < 1000000 && !chip.irq(); ++i) {
      run(10);
    }
    REQUIRE(chip.irq());
    return read(0x17);
  }
  void count(int value) {
    write(0x12, value >> 16);
    write(0x13, value >> 8);
    write(0x14, value);
  }
  // SELECT-WITH-ATN-AND-TRANSFER, up to its first interrupt; DMA of what `data` holds, or fills it.
  int transfer(int id, const std::vector<int>& command, std::vector<std::uint8_t>& data, bool in, int control = 0x88) {
    write(0x01, control);
    write(0x0F, 0);
    write(0x15, id);
    for (std::size_t i = 0; i < command.size(); ++i) {
      write(0x03 + static_cast<int>(i), command[i]);
    }
    write(0x00, static_cast<int>(command.size()));
    count(static_cast<int>(data.size()));
    write(0x18, 0x08);
    return pump(data, 0, in);
  }
  int pump(std::vector<std::uint8_t>& data, std::size_t at, bool in) {
    for (int i = 0; i < 1000000 && !chip.irq(); ++i) {
      run(10);
      while (chip.data_request()) {
        REQUIRE(at < data.size());
        CHECK(chip.data_in() == in);
        if (in) {
          data[at++] = chip.dma_read(chip.request_clock());
        } else {
          chip.dma_write(data[at++], chip.request_clock());
        }
        chip.run_to(clock);
      }
    }
    REQUIRE(chip.irq());
    return read(0x17);
  }
};

} // namespace

TEST_CASE("WD33C93: a selection that nothing answers times out", "[wd33c93]") {
  Rig rig;
  rig.write(0x15, 5);
  rig.write(0x18, 0x06);
  CHECK((rig.chip.auxiliary_status() & Wd33c93::kBusy) != 0);
  const std::int64_t start = rig.clock;
  CHECK(rig.wait_interrupt() == 0x42);
  CHECK(rig.clock - start > 2 * 80000);
  CHECK(rig.clock - start < 2 * 80000 + 1000);
  CHECK(rig.chip.auxiliary_status() == 0);
}

TEST_CASE("WD33C93: SELECT-AND-TRANSFER writes and reads blocks by DMA", "[wd33c93]") {
  Rig rig;
  std::vector<std::uint8_t> sent(1024);
  for (std::size_t i = 0; i < sent.size(); ++i) {
    sent[i] = static_cast<std::uint8_t>(i * 7);
  }
  CHECK(rig.transfer(kDisk, {0x0A, 0, 0, 5, 2, 0}, sent, false) == 0x16);
  CHECK(rig.read(0x0F) == 0); // the target's status
  CHECK(rig.read(0x10) == 0x60);
  CHECK(std::equal(sent.begin(), sent.end(), rig.medium.bytes.begin() + 5 * 512));
  std::vector<std::uint8_t> received(1024);
  CHECK(rig.transfer(kDisk, {0x28, 0, 0, 0, 0, 5, 0, 0, 2, 0}, received, true) == 0x16);
  CHECK(received == sent);
  CHECK_FALSE(rig.chip.irq());
}

TEST_CASE("WD33C93: without the ending-disconnect bit, the disconnection is an interrupt of its own", "[wd33c93]") {
  Rig rig;
  std::vector<std::uint8_t> identity(36);
  CHECK(rig.transfer(kDisk, {0x12, 0, 0, 0, 36, 0}, identity, true, 0x80) == 0x16);
  CHECK(identity[8] == 'V');
  CHECK(rig.wait_interrupt() == 0x85);
}

TEST_CASE("WD33C93: a count that runs out in the data pauses the command, which goes on with a new count",
          "[wd33c93]") {
  Rig rig;
  rig.medium.bytes[3 * 512 + 511] = 0x5A;
  std::vector<std::uint8_t> first(100);
  CHECK(rig.transfer(kDisk, {0x08, 0, 0, 3, 1, 0}, first, true) == 0x49); // more data in is asked for
  CHECK(rig.read(0x10) == 0x46);
  std::vector<std::uint8_t> rest(412);
  rig.count(412);
  rig.write(0x18, 0x08);
  CHECK(rig.pump(rest, 0, true) == 0x16);
  CHECK(rest.back() == 0x5A);
}

TEST_CASE("WD33C93: phase by phase with TRANSFER INFO, bytes by the data register", "[wd33c93]") {
  Rig rig;
  rig.write(0x01, 0x00); // no DMA
  rig.write(0x15, kDisk);
  rig.write(0x18, 0x06);
  CHECK(rig.wait_interrupt() == 0x11);
  CHECK(rig.wait_interrupt() == 0x8E); // message out
  const auto send = [&](const std::vector<int>& bytes) {
    rig.count(static_cast<int>(bytes.size()));
    rig.write(0x18, 0x20);
    for (const int byte : bytes) {
      while ((rig.chip.auxiliary_status() & Wd33c93::kDataReady) == 0) {
        rig.run(5);
      }
      rig.write(0x19, byte);
    }
    return rig.wait_interrupt();
  };
  const auto receive = [&](int size, std::vector<int>& bytes) {
    rig.count(size);
    rig.write(0x18, 0x20);
    for (int i = 0; i < size; ++i) {
      while ((rig.chip.auxiliary_status() & Wd33c93::kDataReady) == 0) {
        rig.run(5);
      }
      bytes.push_back(rig.read(0x19));
    }
    return rig.wait_interrupt();
  };
  CHECK(send({0x80}) == 0x1A);                 // then the command
  CHECK(send({0x12, 0, 0, 0, 36, 0}) == 0x19); // then data in
  std::vector<int> identity;
  CHECK(receive(36, identity) == 0x1B); // then the status
  CHECK(identity[8] == 'V');
  std::vector<int> status;
  CHECK(receive(1, status) == 0x1F); // then the message
  CHECK(status[0] == 0);
  std::vector<int> message;
  CHECK(receive(1, message) == 0x20); // held until its ACK is negated
  CHECK(message[0] == 0);
  rig.write(0x18, 0x03);
  CHECK(rig.wait_interrupt() == 0x85);
}

TEST_CASE("WD33C93: a command given while an interrupt waits is ignored", "[wd33c93]") {
  Rig rig;
  rig.write(0x15, 5);
  rig.write(0x02, 1);
  rig.write(0x18, 0x06);
  while (!rig.chip.irq()) {
    rig.run(100);
  }
  rig.write(0x18, 0x06);
  CHECK((rig.chip.auxiliary_status() & Wd33c93::kCommandIgnored) != 0);
  CHECK((rig.chip.auxiliary_status() & Wd33c93::kBusy) == 0);
}

TEST_CASE("WD33C93: another logical unit has no disk, by the command or by IDENTIFY", "[wd33c93]") {
  Rig rig;
  std::vector<std::uint8_t> identity(36);
  CHECK(rig.transfer(kDisk, {0x12, 0x20, 0, 0, 36, 0}, identity, true) == 0x16);
  CHECK(identity[0] == 0x7F);
}

TEST_CASE("WD33C93: the CD drive names itself and says it has no disc", "[wd33c93][scsicdrom]") {
  Rig rig;
  std::vector<std::uint8_t> identity(36);
  CHECK(rig.transfer(kCdrom, {0x12, 0, 0, 0, 36, 0}, identity, true) == 0x16);
  CHECK(identity[0] == 5);          // a CD-ROM
  CHECK((identity[1] & 0x80) != 0); // removable
  CHECK(identity[2] == 2);
  std::vector<std::uint8_t> nothing;
  // TEST UNIT READY: the phase after the command is the status, so a count of 0 does no harm
  CHECK(rig.transfer(kCdrom, {0, 0, 0, 0, 0, 0}, nothing, true) == 0x16);
  CHECK(rig.read(0x0F) == 2); // CHECK CONDITION
  std::vector<std::uint8_t> sense(18);
  CHECK(rig.transfer(kCdrom, {3, 0, 0, 0, 18, 0}, sense, true) == 0x16);
  CHECK((sense[2] & 0x0F) == 2); // NOT READY
}

TEST_CASE("WD33C93: a state taken in a transfer goes on the same", "[wd33c93]") {
  Rig rig;
  std::ranges::fill(rig.medium.bytes, std::uint8_t{0x3C});
  rig.write(0x01, 0x88);
  rig.write(0x15, kDisk);
  const std::vector<int> command{0x08, 0, 0, 0, 1, 0};
  for (std::size_t i = 0; i < command.size(); ++i) {
    rig.write(0x03 + static_cast<int>(i), command[i]);
  }
  rig.count(512);
  rig.write(0x18, 0x08);
  std::vector<std::uint8_t> data(512);
  std::size_t at = 0;
  while (at < 200) {
    rig.run(10);
    while (rig.chip.data_request() && at < 200) {
      data[at++] = rig.chip.dma_read(rig.chip.request_clock());
    }
  }
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  rig.chip.sync_state(writer);
  rig.chain.sync_state(writer);

  Rig other;
  other.medium.bytes = rig.medium.bytes;
  auto reader = emu::StateArchive::reader(bytes);
  other.chip.sync_state(reader);
  other.chain.sync_state(reader);
  other.clock = rig.clock;
  CHECK(other.pump(data, at, true) == 0x16);
  CHECK(std::ranges::all_of(data, [](std::uint8_t byte) { return byte == 0x3C; }));
}

TEST_CASE("WD33C93: whatever a damaged state holds, the chip and its targets stay inside their buffers", "[wd33c93]") {
  Rig rig;
  std::vector<std::uint8_t> data(512);
  CHECK(rig.transfer(kDisk, {0x08, 0, 0, 0, 1, 0}, data, true) == 0x16);
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  rig.chip.sync_state(writer);
  rig.chain.sync_state(writer);
  int loaded = 0;
  for (std::size_t at = 0; at < bytes.size(); at += at < 2048 ? 1 : 61) {
    for (const std::byte value : {std::byte{0xFF}, std::byte{0x7F}, std::byte{0x01}}) {
      auto damaged = bytes;
      damaged[at] = value;
      Rig other;
      try {
        auto reader = emu::StateArchive::reader(damaged);
        other.chip.sync_state(reader);
        other.chain.sync_state(reader);
      } catch (const std::exception&) {
        continue; // the archive itself noticed
      }
      ++loaded;
      for (int step = 0; step < 20; ++step) {
        static_cast<void>(other.chain.data());
        other.chain.acknowledge(0);
        other.chain.release_acknowledge(step * 1000);
        other.chain.run_to(step * 1000 + 999);
      }
      static_cast<void>(other.read(0x17));
    }
  }
  CHECK(loaded > 0);
}
