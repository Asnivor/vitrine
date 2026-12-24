// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The controller driven as its programmer's manual shows (agatcomp.ru, section 5), a cycle at a time.

#include "devices/storage/floppy/controllers/agat840/agat840.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr int kReady = 0x80;
constexpr int kNoSync = 0x40;

struct Bench {
  Agat840 controller;
  agat_disk::Image disk = agat_disk::Image::load(blank(), "dsk");

  Bench() {
    controller.reset();
    controller.mount(0, &disk);
    controller.write(3, 0x0F); // motor on
    controller.write(7, 0x09); // reading sets the ready bit
  }

  static std::vector<std::uint8_t> blank() {
    std::vector<std::uint8_t> data(agat_disk::kRawSize);
    for (std::size_t at = 0; at < data.size(); ++at) {
      data[at] = static_cast<std::uint8_t>(at / agat_disk::kSectorSize + at);
    }
    return data;
  }

  // Runs until a bit of the hand-shake is as wanted.
  bool wait(int bit, bool set) {
    constexpr int kTooLong = 300'000; // more than a turn
    for (int cycle = 0; cycle < kTooLong; ++cycle) {
      if (((controller.peek(6) & bit) != 0) == set) {
        return true;
      }
      controller.tick();
    }
    return false;
  }
  int next_byte() {
    REQUIRE(wait(kReady, true));
    return controller.read(4);
  }
  // Up to the bytes after a sync byte.
  void find_sync() {
    controller.write(10, 0);
    REQUIRE(wait(kNoSync, false));
    next_byte(); // the sync byte itself
  }
  void put(int value) {
    REQUIRE(wait(kReady, true));
    controller.write(5, static_cast<std::uint8_t>(value));
  }
};

} // namespace

TEST_CASE("The Agat's 840K controller reads a sector's address and data", "[agat840]") {
  Bench bench;
  bench.controller.write(3, 0x05); // inwards
  bench.controller.write(9, 0);
  bench.controller.write(9, 0);
  bench.controller.write(3, 0x09);               // the second side
  CHECK((bench.controller.peek(1) & 0x40) != 0); // not on track 0
  for (int tries = 0;; ++tries) {
    REQUIRE(tries < 100);
    bench.find_sync();
    if (bench.next_byte() == 0x95) {
      break;
    }
  }
  CHECK(bench.next_byte() == 0x6A);
  CHECK(bench.next_byte() == 0xFE);
  CHECK(bench.next_byte() == 5); // cylinder 2, side 1
  const int sector = bench.next_byte();
  bench.find_sync();
  CHECK(bench.next_byte() == 0x6A);
  CHECK(bench.next_byte() == 0x95);
  const auto first = static_cast<std::uint8_t>(5 * static_cast<int>(agat_disk::kSectors) + sector);
  CHECK(bench.next_byte() == first);
  CHECK(bench.next_byte() == static_cast<std::uint8_t>(first + 1));
}

TEST_CASE("The Agat's 840K controller writes a field that it then reads", "[agat840]") {
  Bench bench;
  bench.find_sync();
  bench.controller.write(3, 0x0D); // writing
  bench.controller.write(7, 0x08);
  bench.controller.write(7, 0x05); // its own ready bit
  for (int gap = 0; gap < 20; ++gap) {
    bench.put(0xAA);
  }
  bench.put(0xA4);
  bench.put(0xFF);
  bench.controller.write(8, 0); // a sync byte
  bench.put(0x12);
  bench.put(0x34);
  bench.put(0xAA);
  bench.put(0xAA);
  bench.controller.write(3, 0x0C);
  bench.controller.write(7, 0x04);
  bench.controller.write(7, 0x09);
  CHECK(bench.disk.has_writes());
  bool found = false;
  for (int tries = 0; tries < 100 && !found; ++tries) {
    bench.find_sync();
    found = bench.next_byte() == 0x12 && bench.next_byte() == 0x34;
  }
  CHECK(found);
}

TEST_CASE("The Agat's 840K drives tell of themselves", "[agat840]") {
  Agat840 controller;
  controller.reset();
  CHECK((controller.peek(1) & 0x80) != 0); // no disk: not ready
  auto disk = agat_disk::Image::load(Bench::blank(), "dsk");
  disk.set_write_protected(true);
  controller.mount(1, &disk);
  controller.write(3, 0x07); // the second drive
  controller.write(3, 0x0F);
  CHECK((controller.peek(1) & 0x80) == 0);
  CHECK((controller.peek(1) & 0x40) == 0); // on track 0
  CHECK((controller.peek(1) & 0x20) == 0); // protected
  CHECK(controller.motor(1));
  // it runs for a second after it is switched off
  controller.write(3, 0x0E);
  for (int cycle = 0; cycle < Agat840::kClockHz / Agat840::kCycleClocks + 2; ++cycle) {
    controller.tick();
  }
  CHECK_FALSE(controller.motor(1));
  controller.write(9, 0); // against the stop
  CHECK(controller.drive(1).cylinder == 0);
  CHECK(controller.drive(1).bumps == 1);
}
