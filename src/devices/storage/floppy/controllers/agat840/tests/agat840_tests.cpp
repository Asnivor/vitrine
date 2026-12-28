// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The controller driven as its programmer's manual shows (agatcomp.ru, section 5), a cycle at a time.

#include "devices/storage/floppy/controllers/agat840/agat840.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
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

TEST_CASE("The Agat 840K reset status has no drive or sync field", "[agat840]") {
  Agat840 controller;
  controller.reset();

  // 0x10 means no index hole, 0x80 means not ready, and 0x40 means no sync byte is visible.
  CHECK(controller.peek(1) == 0x90);
  CHECK(controller.peek(2) == 0);
  CHECK((controller.peek(6) & 0x40) != 0);
  CHECK((controller.peek(6) & 0x80) == 0);
}

TEST_CASE("The Agat 840K steps inward until the last cylinder", "[agat840]") {
  Agat840 controller;
  controller.reset();
  auto disk = agat_disk::Image::load(Bench::blank(), "dsk");
  controller.mount(0, &disk);
  controller.write(3, 0x05); // set port C bit 2: step inward

  for (int step = 0; step < agat_disk::kCylinders + 5; ++step) {
    controller.write(9, 0);
  }

  // One step is permitted for each port write, and cylinder 79 is the final position.
  CHECK(controller.drive(0).cylinder == agat_disk::kCylinders - 1);
  CHECK(controller.drive(0).steps == agat_disk::kCylinders + 5);
  CHECK(controller.drive(0).bumps == 0);
  CHECK((controller.peek(1) & 0x40) != 0);

  controller.write(3, 0x04); // clear port C bit 2: step outward
  controller.write(9, 0);
  CHECK(controller.drive(0).cylinder == agat_disk::kCylinders - 2);
  CHECK(controller.drive(0).steps == agat_disk::kCylinders + 6);
}

TEST_CASE("The Agat 840K sync flip-flop stays armed until a sync byte", "[agat840]") {
  Bench bench;

  bench.controller.write(10, 0); // arm the clock-missing flip-flop
  CHECK((bench.controller.peek(6) & 0x40) != 0);
  bench.find_sync();
  CHECK((bench.controller.peek(6) & 0x40) == 0);
  bench.controller.write(10, 0);
  CHECK((bench.controller.peek(6) & 0x40) != 0);
  bench.find_sync();
  CHECK((bench.controller.peek(6) & 0x40) == 0);
}

TEST_CASE("The Agat 840K savestate continues a byte operation alike", "[agat840]") {
  Bench first_bench;
  first_bench.controller.write(3, 0x0D); // set writing
  first_bench.controller.write(5, 0xA5);
  for (int cycle = 0; cycle < 100; ++cycle) {
    first_bench.controller.tick();
  }

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first_bench.controller.sync_state(writer);
  writer.finish();

  Agat840 second;
  second.reset();
  auto second_disk = agat_disk::Image::load(Bench::blank(), "dsk");
  second.mount(0, &second_disk);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  for (int cycle = 0; cycle < 100; ++cycle) {
    first_bench.controller.tick();
    second.tick();
  }

  // 200 CPU cycles make 14,000 master-clock parts, or six 32 us bytes; both heads must advance alike.
  CHECK(second.drive(0).position == first_bench.controller.drive(0).position);
  CHECK(second.peek(6) == first_bench.controller.peek(6));
  CHECK(second.peek(1) == first_bench.controller.peek(1));
}
