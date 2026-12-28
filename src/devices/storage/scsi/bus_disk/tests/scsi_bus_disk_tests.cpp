// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using vitrine::devices::AtaImage;
using vitrine::devices::ScsiBusDisk;
using vitrine::devices::ScsiInitiatorLines;

namespace {

constexpr int kId = 3;

struct Rig {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(4 * AtaImage::kSectorSize);
  AtaImage image = *AtaImage::open(bytes);
  ScsiBusDisk disk{kId, 1'000'000};
  ScsiInitiatorLines bus;
  std::uint64_t now = 0;

  Rig() { disk.attach(&image); }

  void select() {
    bus.select = true;
    bus.data = 1 << kId;
    disk.update(bus, now);
    bus.select = false;
    disk.update(bus, now);
  }

  void pump() {
    ++now;
    disk.update(bus, now);
  }

  void send(const std::vector<std::uint8_t>& command) {
    for (const std::uint8_t value : command) {
      while (!disk.lines().request) {
        pump();
      }
      bus.acknowledge = true;
      bus.data = value;
      disk.update(bus, now);
      bus.acknowledge = false;
      pump();
    }
  }

  std::uint8_t status() {
    while (!disk.lines().request) {
      pump();
    }
    const std::uint8_t value = disk.lines().data;
    bus.acknowledge = true;
    disk.update(bus, now);
    bus.acknowledge = false;
    pump();
    while (!disk.lines().request) {
      pump();
    }
    bus.acknowledge = true;
    disk.update(bus, now);
    bus.acknowledge = false;
    pump();
    return value;
  }

  std::vector<std::uint8_t> receive(std::size_t count) {
    std::vector<std::uint8_t> answer;
    answer.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      while (!disk.lines().request) {
        pump();
      }
      answer.push_back(disk.lines().data);
      bus.acknowledge = true;
      disk.update(bus, now);
      bus.acknowledge = false;
      pump();
    }
    return answer;
  }

  void send_data(const std::vector<std::uint8_t>& data) {
    for (const std::uint8_t value : data) {
      while (!disk.lines().request) {
        pump();
      }
      bus.acknowledge = true;
      bus.data = value;
      disk.update(bus, now);
      bus.acknowledge = false;
      pump();
    }
  }
};

void fill(Rig& rig) {
  for (std::size_t i = 0; i < rig.bytes.size(); ++i) {
    rig.bytes[i] = static_cast<std::uint8_t>(i / AtaImage::kSectorSize + i % 251);
  }
  rig.image = *AtaImage::open(rig.bytes);
  rig.disk.attach(&rig.image);
}

} // namespace

// [bus_disk]
TEST_CASE("SCSI bus disk: read first and last sector, then reject one past the end", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x08, 0, 0, 0, 1, 0});
  std::vector<std::uint8_t> first = rig.receive(512);
  CHECK(first == std::vector<std::uint8_t>(rig.bytes.begin(), rig.bytes.begin() + 512));
  CHECK(rig.status() == 0);

  rig.select();
  rig.send({0x08, 0, 0, 3, 1, 0});
  std::vector<std::uint8_t> last = rig.receive(512);
  CHECK(last == std::vector<std::uint8_t>(rig.bytes.begin() + 3 * 512, rig.bytes.end()));
  CHECK(rig.status() == 0);

  rig.select();
  rig.send({0x08, 0, 0, 4, 1, 0});
  CHECK(rig.status() == 2);
  rig.select();
  rig.send({0x03, 0, 0, 0, 18, 0});
  auto sense = rig.receive(18);
  CHECK(sense[2] == 5);
  CHECK(sense[12] == 0x21);
}

TEST_CASE("SCSI bus disk: writes read back and protection or absence is reported", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  std::vector<std::uint8_t> written(512, 0x5A);
  rig.send({0x0A, 0, 0, 1, 1, 0});
  rig.send_data(written);
  CHECK(rig.status() == 0);
  CHECK(rig.image.written_sectors() == 1);

  rig.select();
  rig.send({0x28, 0, 0, 0, 0, 1, 0, 0, 1, 0});
  CHECK(rig.receive(512) == written);
  CHECK(rig.status() == 0);

  rig.disk.set_write_protected(true);
  rig.select();
  rig.send({0x0A, 0, 0, 0, 1, 0});
  CHECK(rig.status() == 2);

  rig.disk.attach(nullptr);
  rig.bus.select = true;
  rig.bus.data = 1 << kId;
  rig.disk.update(rig.bus, rig.now);
  CHECK_FALSE(rig.disk.busy());
}
