// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/cdrom/scsi_cdrom.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::ScsiCdrom;

namespace {

constexpr int kId = 4;
constexpr std::int64_t kClock = 14'187'580;

struct Rig {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(4 * 2048);
  vitrine::devices::optical::CdImage disc = vitrine::devices::optical::CdImage::from_iso(bytes);
  ScsiCdrom cdrom{kId, kClock, 7};
  std::int64_t clock = 0;

  Rig() { cdrom.drive().set_disc(&disc); }

  void select() { REQUIRE(cdrom.select(static_cast<std::uint8_t>(1 << kId), false, clock)); }

  void send(const std::vector<std::uint8_t>& command) {
    cdrom.run_to(clock);
    for (const std::uint8_t value : command) {
      while (!cdrom.request()) {
        clock += 1;
        cdrom.run_to(clock);
      }
      cdrom.acknowledge(value);
      cdrom.release_acknowledge(clock);
    }
  }

  std::vector<std::uint8_t> receive(std::size_t count) {
    std::vector<std::uint8_t> answer;
    answer.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      while (!cdrom.request()) {
        clock += 100;
        cdrom.run_to(clock);
      }
      REQUIRE(cdrom.phase() == ScsiCdrom::Phase::kDataIn);
      answer.push_back(cdrom.data());
      cdrom.acknowledge(cdrom.data());
      cdrom.release_acknowledge(clock);
    }
    return answer;
  }

  std::uint8_t status() {
    for (int i = 0; i < 100'000 && cdrom.busy() && cdrom.phase() != ScsiCdrom::Phase::kStatus; ++i) {
      clock += 100;
      cdrom.run_to(clock);
      if (cdrom.request()) {
        cdrom.acknowledge(0);
        cdrom.release_acknowledge(clock);
      }
    }
    REQUIRE(cdrom.phase() == ScsiCdrom::Phase::kStatus);
    while (!cdrom.request()) {
      clock += 1;
      cdrom.run_to(clock);
    }
    const std::uint8_t value = cdrom.data();
    cdrom.acknowledge(value);
    cdrom.release_acknowledge(clock);
    clock += 1;
    cdrom.run_to(clock);
    if (cdrom.request()) {
      cdrom.acknowledge(0);
      cdrom.release_acknowledge(clock);
    }
    return value;
  }
};

} // namespace

// [cdrom]
TEST_CASE("SCSI CD-ROM: selection, inquiry and a logical-unit miss", "[cdrom][scsi]") {
  Rig rig;
  rig.select();
  rig.send({0x12, 0, 0, 0, 36, 0});
  for (int i = 0; i < 36; ++i) {
    while (!rig.cdrom.request()) {
      rig.clock += 1;
      rig.cdrom.run_to(rig.clock);
    }
    rig.cdrom.acknowledge(rig.cdrom.data());
    rig.cdrom.release_acknowledge(rig.clock);
  }
  CHECK(rig.status() == 0);

  Rig other;
  other.select();
  other.send({0x12, 0x20, 0, 0, 36, 0});
  CHECK(other.status() == 0);
}

TEST_CASE("SCSI CD-ROM: READ(6) delivers a 2048-byte sector", "[cdrom][scsi]") {
  Rig rig;
  rig.select();
  rig.send({0, 0, 0, 0, 0, 0}); // the first command after a disc went in is told so
  CHECK(rig.status() == 2);
  for (int i = 0; i < 1000 && rig.cdrom.busy(); ++i) {
    rig.clock += 100;
    rig.cdrom.run_to(rig.clock);
    if (rig.cdrom.request()) { // its closing message
      rig.cdrom.acknowledge(0);
      rig.cdrom.release_acknowledge(rig.clock);
    }
  }
  rig.select();
  rig.send({0x08, 0, 0, 0, 1, 0});
  for (int i = 0; i < 2048; ++i) {
    while (!rig.cdrom.request()) {
      rig.clock += 100;
      rig.cdrom.run_to(rig.clock);
    }
    CHECK(rig.cdrom.phase() == ScsiCdrom::Phase::kDataIn);
    rig.cdrom.acknowledge(rig.cdrom.data());
    rig.cdrom.release_acknowledge(rig.clock);
  }
  CHECK(rig.status() == 0);
}

TEST_CASE("SCSI CD-ROM: state round-trip preserves a read in progress", "[cdrom][scsi]") {
  Rig rig;
  rig.select();
  rig.send({0x08, 0, 0, 0, 1, 0});

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  rig.cdrom.sync_state(writer);

  Rig restored;
  restored.select();
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  restored.cdrom.sync_state(reader);
  CHECK(restored.cdrom.busy());
  CHECK(restored.cdrom.phase() == rig.cdrom.phase());
  CHECK(restored.cdrom.next_event() == rig.cdrom.next_event());
}
