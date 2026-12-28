// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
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

TEST_CASE("SCSI bus disk: reset leaves it unselected and ready for selection", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  CHECK(rig.disk.busy());
  rig.bus.reset = true;
  rig.disk.update(rig.bus, rig.now);
  rig.bus.reset = false;

  CHECK_FALSE(rig.disk.busy());
  CHECK(rig.disk.attached());
  rig.select();
  rig.send({0x00, 0, 0, 0, 0, 0});
  CHECK(rig.status() == 0);
}

TEST_CASE("SCSI bus disk: inquiry reports SCSI 1 and the ST225N identity", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x12, 0, 0, 0, 36, 0});
  const auto answer = rig.receive(36);
  CHECK(rig.status() == 0);
  CHECK(answer[0] == 0); // direct-access device
  CHECK(answer[2] == 1); // ANSI SCSI-1
  CHECK(answer[3] == 1); // the response is in the common command set
  CHECK(answer[4] == 31);
  CHECK(std::string(answer.begin() + 8, answer.begin() + 16) == "SEAGATE ");
  CHECK(std::string(answer.begin() + 16, answer.begin() + 32) == "          ST225N");
  CHECK(std::string(answer.begin() + 32, answer.begin() + 36) == "1.00");
}

TEST_CASE("SCSI bus disk: read capacity names the last LBA and 512-byte blocks", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  const auto answer = rig.receive(8);
  CHECK(rig.status() == 0);
  CHECK(answer == std::vector<std::uint8_t>({0, 0, 0, 3, 0, 0, 2, 0}));
}

TEST_CASE("SCSI bus disk: geometry mode sense gives 512-byte ST225N geometry", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x1A, 0, 0x04, 0, 64, 0});
  const auto answer = rig.receive(32);
  CHECK(rig.status() == 0);
  CHECK(answer[0] == 31); // 32-byte reply, counting the length byte itself
  CHECK(answer[2] == 0);
  CHECK(answer[3] == 8);
  CHECK(answer[4] == 0);
  CHECK(answer[5] == 0);
  CHECK(answer[6] == 0);
  CHECK(answer[7] == 4); // four sectors
  CHECK(answer[8] == 0);
  CHECK(answer[9] == 0);
  CHECK(answer[10] == 2);
  CHECK(answer[11] == 0); // 512 bytes
  CHECK(answer[12] == 4);
  CHECK(answer[13] == 18);
  CHECK(answer[14] == 0);
  CHECK(answer[15] == 0);
  CHECK(answer[16] == 1); // one cylinder
  CHECK(answer[17] == 2); // two heads
}

TEST_CASE("SCSI bus disk: an unknown mode sense page is rejected", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x1A, 0, 0x05, 0, 64, 0});
  CHECK(rig.status() == 2);
  rig.select();
  rig.send({0x03, 0, 0, 0, 18, 0});
  const auto sense = rig.receive(18);
  CHECK(sense[2] == 5);
  CHECK(sense[12] == 0x24); // invalid field in parameter list
}

TEST_CASE("SCSI bus disk: a ten-byte zero-length transfer succeeds, but one beyond the end fails", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);

  rig.select();
  rig.send({0x28, 0, 0, 0, 0, 3, 0, 0, 0, 0});
  CHECK(rig.status() == 0);

  rig.select();
  rig.send({0x28, 0, 0, 0, 0, 4, 0, 0, 1, 0});
  CHECK(rig.status() == 2);
  rig.select();
  rig.send({0x03, 0, 0, 0, 18, 0});
  const auto sense = rig.receive(18);
  CHECK(sense[2] == 5);
  CHECK(sense[12] == 0x21); // logical block address out of range
}

TEST_CASE("SCSI bus disk: write-protect sense is reported and then cleared", "[bus_disk][scsi]") {
  Rig rig;
  fill(rig);
  rig.disk.set_write_protected(true);

  rig.select();
  rig.send({0x0A, 0, 0, 0, 1, 0});
  CHECK(rig.status() == 2);

  rig.select();
  rig.send({0x03, 0, 0, 0, 18, 0});
  const auto sense = rig.receive(18);
  CHECK(rig.status() == 0);
  CHECK(sense[2] == 7);     // data protect
  CHECK(sense[12] == 0x27); // write protected

  rig.disk.set_write_protected(false);
  rig.select();
  rig.send({0x00, 0, 0, 0, 0, 0});
  CHECK(rig.status() == 0);
  rig.select();
  rig.send({0x03, 0, 0, 0, 18, 0});
  const auto cleared = rig.receive(18);
  CHECK(cleared[2] == 0);
  CHECK(cleared[12] == 0);
}

TEST_CASE("SCSI bus disk: savestate resumes a half-written sector on another disk", "[bus_disk][scsi]") {
  Rig first;
  fill(first);
  first.select();
  first.send({0x0A, 0, 0, 1, 1, 0});

  const std::vector<std::uint8_t> first_part(128, 0xC3);
  first.send_data(first_part);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.disk.sync_state(archive);
    first.image.sync_state(archive);
  }

  Rig restored;
  fill(restored);
  restored.now = first.now;
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    restored.disk.sync_state(archive);
    restored.image.sync_state(archive);
  }

  const std::vector<std::uint8_t> rest(512 - first_part.size(), 0xC3);
  first.send_data(rest);
  restored.now = first.now;
  restored.send_data(rest);
  CHECK(first.status() == 0);
  CHECK(restored.status() == 0);

  std::array<std::uint8_t, AtaImage::kSectorSize> first_sector{};
  std::array<std::uint8_t, AtaImage::kSectorSize> restored_sector{};
  CHECK(first.image.read(1, first_sector));
  CHECK(restored.image.read(1, restored_sector));
  CHECK(first_sector == restored_sector);
  std::array<std::uint8_t, AtaImage::kSectorSize> expected_sector{};
  expected_sector.fill(0xC3);
  CHECK(first_sector == expected_sector);
}
