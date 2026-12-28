// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using vitrine::devices::ScsiBusTarget;
using vitrine::devices::ScsiInitiatorLines;

namespace {

struct Target final : ScsiBusTarget {
  std::uint32_t lba = 0;
  std::uint32_t count = 0;
  std::uint32_t read_lba = 0;
  std::uint32_t written_lba = 0;

  Target() : ScsiBusTarget(2, 100, 512) { set_attached(true); }

  void run_command(std::uint64_t now) override {
    switch (command()[0]) {
    case 0x08:
      lba = lba6();
      count = blocks6();
      send_blocks(lba, count, now, 10);
      break;
    case 0x28:
      lba = lba10();
      count = blocks10();
      send_blocks(lba, count, now, 10);
      break;
    case 0x0A:
      lba = lba6();
      count = blocks6();
      take_blocks(lba, count, now, 10);
      break;
    default:
      fail(kIllegalRequest, kBadOpcode, now);
      break;
    }
  }

  void read_block(std::uint32_t lba) override {
    read_lba = lba;
    std::fill(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(block_bytes()), 0xA5);
  }

  void write_block(std::uint32_t lba) override { written_lba = lba; }

  void sync_state(vitrine::emu::StateArchive& archive) { sync_target(archive); }
};

struct Rig {
  Target target;
  ScsiInitiatorLines bus;
  std::uint64_t now = 0;

  Rig() {
    bus.select = true;
    bus.data = 1 << 2;
  }

  void update() { target.update(bus, now); }

  void acknowledge(std::uint8_t value) {
    bus.acknowledge = true;
    bus.data = value;
    update();
    bus.acknowledge = false;
  }

  void send(const std::vector<std::uint8_t>& bytes) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      REQUIRE(target.attached());
      if (i == 0) {
        update();
      } else {
        now += 1;
        update();
      }
      while (!target.lines().request) {
        now += 1;
        update();
      }
      acknowledge(bytes[i]);
      now += 1;
      update();
    }
  }
};

} // namespace

// [bus_target]
TEST_CASE("SCSI bus target: selection and SCSI-1 command lengths", "[bus_target][scsi]") {
  Rig rig;
  rig.update();
  CHECK(rig.target.busy());
  CHECK(rig.target.lines().busy);

  rig.bus.select = false;
  rig.update();
  CHECK(rig.target.lines().phase() == 2); // C/D asserted, I/O clear: command phase
  rig.send({0x08, 0x12, 0x34, 0x56, 2, 0});
  CHECK(rig.target.lba == 0x123456);
  CHECK(rig.target.count == 2);
  CHECK(rig.target.lines().phase() == 1); // I/O: data in
}

TEST_CASE("SCSI bus target: ten-byte LBA and block transfer positions", "[bus_target][scsi]") {
  Rig rig;
  rig.update();
  rig.bus.select = false;
  rig.update();
  rig.send({0x28, 0, 0x12, 0x34, 0x56, 0x78, 0, 0, 2, 0});
  CHECK(rig.target.lba == 0x12345678);
  CHECK(rig.target.count == 2);
  CHECK(rig.target.lines().phase() == 1);
}

TEST_CASE("SCSI bus target: state round-trip preserves a selected command", "[bus_target][scsi]") {
  Target target;
  ScsiInitiatorLines bus;
  bus.select = true;
  bus.data = 1 << 2;
  target.update(bus, 10);
  bus.select = false;
  target.update(bus, 10);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  target.sync_state(writer);

  Target restored;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  restored.sync_state(reader);
  CHECK(restored.busy());
  CHECK(restored.lines().busy);
  CHECK(restored.lines().phase() == 2);
}

TEST_CASE("SCSI bus target: a bus reset releases a selected target", "[bus_target][scsi]") {
  Rig rig;
  rig.update();
  rig.bus.select = false;
  rig.update();
  CHECK(rig.target.lines().phase() == 2);

  rig.bus.reset = true;
  rig.update();
  CHECK(!rig.target.busy());
  CHECK(!rig.target.lines().busy);
  CHECK(rig.target.lines().phase() == 0);
  // The RST line makes the target release BSY and clears every phase line.
  rig.bus.reset = false;
  rig.update();
  CHECK(!rig.target.busy());
}
