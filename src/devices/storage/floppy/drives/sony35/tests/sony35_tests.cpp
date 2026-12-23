// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/sony35/sony35.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 7833600;
constexpr std::uint8_t kStrobe = 8;

// A register is SEL in bit 3 above the three phase lines.
bool sense(Sony35Drive& drive, int reg, std::uint64_t now) {
  drive.set_select((reg & 8) != 0);
  drive.set_phases(now, static_cast<std::uint8_t>(reg & 7));
  return drive.sense(now);
}

void command(Sony35Drive& drive, int reg, std::uint64_t now) {
  drive.set_select((reg & 8) != 0);
  drive.set_phases(now, static_cast<std::uint8_t>(reg & 7));
  drive.set_phases(now, static_cast<std::uint8_t>((reg & 7) | kStrobe));
  drive.set_phases(now, static_cast<std::uint8_t>(reg & 7));
}

std::shared_ptr<SonyDisk> filled_disk(bool double_sided) {
  const auto loaded = load_mac_disk(std::vector<std::uint8_t>(double_sided ? 819200 : 409600, 0xe5));
  return std::make_shared<SonyDisk>(loaded.disk);
}

constexpr int kStep = 1;
constexpr int kMotor = 2;
constexpr int kInwards = 0;
constexpr int kOutwards = 4;
constexpr int kEject = 7;
constexpr int kNoDisk = 8;
constexpr int kNotTrackZero = 10;
constexpr int kTachometer = 11;
constexpr int kNotReady = 14;
constexpr int kNewInterface = 15;

} // namespace

TEST_CASE("Sony 3.5\" drive: its registers say what it is", "[sony35]") {
  for (const auto model : {Sony35Drive::Model::k400K, Sony35Drive::Model::k800K}) {
    const bool big = model == Sony35Drive::Model::k800K;
    Sony35Drive drive(model, kClock);
    CHECK(sense(drive, 7, 0)); // nothing answers a drive that is not enabled
    drive.set_enabled(0, true);
    CHECK_FALSE(sense(drive, 7, 0)); // it is there
    CHECK(sense(drive, 6, 0) == big);
    CHECK(sense(drive, kNewInterface, 0) == big);
    CHECK(sense(drive, kNoDisk, 0));
    drive.insert(filled_disk(big), 0);
    CHECK_FALSE(sense(drive, kNoDisk, 0));
    CHECK(sense(drive, 9, 0));
    drive.disk()->write_protected = true;
    CHECK_FALSE(sense(drive, 9, 0));
    command(drive, kEject, 0);
    CHECK(drive.take_ejected());
    CHECK_FALSE(drive.take_ejected());
    CHECK(sense(drive, kNoDisk, 0));
  }
}

TEST_CASE("Sony 3.5\" drive: the head moves a cylinder a step and stops at the ends", "[sony35]") {
  Sony35Drive drive(Sony35Drive::Model::k800K, kClock);
  drive.set_enabled(0, true);
  CHECK_FALSE(sense(drive, kNotTrackZero, 0));
  command(drive, kInwards, 0);
  for (int i = 0; i < 100; ++i) {
    command(drive, kStep, 0);
  }
  CHECK(drive.cylinder() == 79);
  CHECK(sense(drive, kNotTrackZero, 0));
  command(drive, kOutwards, 0);
  for (int i = 0; i < 100; ++i) {
    command(drive, kStep, 0);
  }
  CHECK(drive.cylinder() == 0);
}

TEST_CASE("Sony 3.5\" drive: the tachometer gives sixty pulses a revolution at each zone's speed", "[sony35]") {
  Sony35Drive drive(Sony35Drive::Model::k800K, kClock);
  drive.set_enabled(0, true);
  drive.insert(filled_disk(true), 0);
  command(drive, kMotor, 0);
  CHECK(sense(drive, kNotReady, 1000));
  constexpr int kSpeeds[] = {394, 429, 472, 525, 590};
  std::uint64_t now = kClock;
  CHECK_FALSE(sense(drive, kNotReady, now));
  for (const int speed : kSpeeds) {
    int edges = 0;
    bool level = sense(drive, kTachometer, now);
    for (std::uint32_t clock = 0; clock < kClock; clock += 64) {
      const bool next = sense(drive, kTachometer, now + clock);
      edges += next != level ? 1 : 0;
      level = next;
    }
    now += kClock;
    CHECK(std::abs(edges - speed * 120 / 60) <= 2);
    for (int i = 0; i < 16; ++i) {
      command(drive, kInwards, now);
      command(drive, kStep, now);
    }
  }
}

TEST_CASE("Sony 3.5\" drive: a 400K drive turns at the speed it is told", "[sony35]") {
  Sony35Drive drive(Sony35Drive::Model::k400K, kClock);
  drive.set_enabled(0, true);
  drive.insert(filled_disk(false), 0);
  command(drive, kMotor, 0);
  drive.set_speed(600000, 0);
  CHECK(drive.speed() == 600000);
  int edges = 0;
  bool level = sense(drive, kTachometer, 0);
  for (std::uint32_t clock = 0; clock < kClock; clock += 64) {
    const bool next = sense(drive, kTachometer, clock);
    edges += next != level ? 1 : 0;
    level = next;
  }
  CHECK(std::abs(edges - 1200) <= 2);
}

TEST_CASE("Sony 3.5\" drive: the flux comes once a revolution where the cells are, two microseconds apart",
          "[sony35]") {
  Sony35Drive drive(Sony35Drive::Model::k800K, kClock);
  drive.set_enabled(0, true);
  drive.insert(filled_disk(true), 0);
  drive.set_select(false);
  command(drive, kMotor, 0);
  const SonyDisk::Track& track = drive.disk()->track(0, 0);
  std::uint32_t reversals = 0;
  for (std::uint32_t cell = 0; cell < track.cell_count; ++cell) {
    reversals += track.cell(cell) ? 1 : 0;
  }
  const std::uint64_t revolution = std::uint64_t{kClock} * 60 / 394;
  std::uint32_t counted = 0;
  std::uint64_t last = 0;
  std::uint64_t shortest = revolution;
  for (std::uint64_t time = drive.next_flux(0, Sony35Drive::kNever); time < revolution;
       time = drive.next_flux(time + 1, Sony35Drive::kNever)) {
    if (last != 0) {
      shortest = std::min(shortest, time - last);
    }
    last = time;
    ++counted;
  }
  CHECK(std::abs(static_cast<int>(counted) - static_cast<int>(reversals)) <= 1);
  // whichever clock it is asked from, a reversal is never missed: the last clock before it, or its own
  std::uint64_t asked = 1000;
  for (int i = 0; i < 20000; ++i) {
    const std::uint64_t next = drive.next_flux(asked, Sony35Drive::kNever);
    REQUIRE(drive.next_flux(next - 1, Sony35Drive::kNever) == next);
    REQUIRE(drive.next_flux(next, Sony35Drive::kNever) == next);
    asked = next + 1;
  }
  CHECK(shortest >= 15);
}

TEST_CASE("Sony 3.5\" drive: what is written is read back from the same place", "[sony35]") {
  Sony35Drive drive(Sony35Drive::Model::k800K, kClock);
  drive.set_enabled(0, true);
  drive.insert(std::make_shared<SonyDisk>(), 0);
  command(drive, kMotor, 0);
  constexpr std::uint64_t kStart = 100000;
  constexpr std::uint64_t kCell = 16;
  constexpr int kCells = 200;
  drive.begin_write(kStart);
  for (int i = 0; i < kCells; ++i) {
    drive.write_cell(kStart + static_cast<std::uint64_t>(i) * kCell, i % 3 != 1);
  }
  drive.end_write(kStart + kCells * kCell);
  CHECK(drive.disk()->has_writes());
  const std::uint64_t revolution = std::uint64_t{kClock} * 60 / 394;
  int seen = 0;
  for (std::uint64_t time = drive.next_flux(kStart + revolution, Sony35Drive::kNever);
       time < kStart + revolution + kCells * kCell; time = drive.next_flux(time + 1, Sony35Drive::kNever)) {
    ++seen;
  }
  CHECK(std::abs(seen - kCells * 2 / 3) <= 3);
}

} // namespace vitrine::devices
