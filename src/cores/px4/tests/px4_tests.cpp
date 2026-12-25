// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Epson PX-4: its serial unit, Epson's protocol with a disk unit byte by byte, and the machines starting their
// ROMs.

#include "cores/px4/serial_unit.h"
#include "cores/shared/epson_drive_line.h"
#include "cores/shared/epson_drives.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <numeric>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::EpsonDriveLine;
using cores::EpsonDrives;
using cores::px4::SerialUnit;
using cores::testing::TestMachine;

constexpr int kClockHz = 3'686'400;
using Bytes = std::vector<std::uint8_t>;

struct LineBench {
  EpsonDrives drives{kClockHz};
  cores::SlotBay bay;
  EpsonDriveLine line{drives};
  std::int64_t now = 0;

  LineBench() { drives.attach(bay); }

  // Sends the bytes, then takes what comes within a second.
  Bytes say(const Bytes& bytes) {
    for (const std::uint8_t byte : bytes) {
      line.heard(byte, now);
    }
    now += kClockHz;
    Bytes out;
    while (const auto byte = line.next(now)) {
      out.push_back(*byte);
    }
    return out;
  }
};

Bytes summed(Bytes block) {
  block.push_back(static_cast<std::uint8_t>(-std::accumulate(block.begin(), block.end(), 0)));
  return block;
}

} // namespace

TEST_CASE("PX-4: a disk unit takes a message and answers it, as in a dump of the line", "[px4]") {
  constexpr std::uint8_t kAcknowledge = 0x06;
  LineBench bench;
  CHECK(bench.say({0x04, 0x31, 0x32, 0x23, 0x05}).empty()); // the second unit isn't there
  CHECK(bench.say({0x04, 0x31, 0x31, 0x23, 0x05}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x01, 0x00, 0x31, 0x23, 0x0D, 0x00, 0x9F}) == Bytes{0x15}); // a wrong sum
  CHECK(bench.say({0x01, 0x00, 0x31, 0x23, 0x0D, 0x00, 0x9E}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x02, 0x00, 0x03, 0xFB}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x04}) == Bytes{0x01, 0x01, 0x23, 0x31, 0x0D, 0x00, 0x9D});
  CHECK(bench.say({kAcknowledge}) == Bytes{0x02, 0x00, 0x03, 0xFB});
  CHECK(bench.say({kAcknowledge}) == Bytes{0x04});
  CHECK(bench.say({0x04}).empty());

  // a record of a disk
  Bytes image(40 * 2 * 16 * 256, 0xE5);
  image[4 * 2 * 16 * 256] = 0x77;
  bench.bay.insert(0, image, "a.img");
  CHECK(bench.say({0x04, 0x31, 0x31, 0x23, 0x05}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x01, 0x00, 0x31, 0x23, 0x77, 0x02, 0x32}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x02, 0x01, 0x04, 0x01, 0x03, 0xF5}) == Bytes{kAcknowledge});
  CHECK(bench.say({0x04}) == Bytes{0x01, 0x01, 0x23, 0x31, 0x77, 0x80, 0xB3});
  const Bytes record = bench.say({kAcknowledge});
  REQUIRE(record.size() == 1 + 129 + 2);
  CHECK(record[1] == 0x77);
  CHECK(record[2] == 0xE5);
  CHECK(record[129] == 0); // the result
  CHECK(summed(Bytes(record.begin(), record.end() - 1)) == record);
}

TEST_CASE("PX-4: the serial unit's characters take their time", "[px4]") {
  constexpr std::uint8_t kSendReady = 0x01;
  constexpr std::uint8_t kReceived = 0x02;
  constexpr std::uint8_t kSendEmpty = 0x04;
  constexpr int kCharacter = kClockHz * 10 / 9600;
  SerialUnit unit(kClockHz);
  unit.set_speed(7);
  unit.write_mode(0x04); // eight bits, one stop bit
  unit.write_command(0x05);
  unit.write_data(0x41, 0);
  CHECK((unit.status() & (kSendReady | kSendEmpty)) == kSendReady);
  unit.write_data(0x42, 0);
  CHECK((unit.status() & (kSendReady | kSendEmpty)) == 0);
  CHECK_FALSE(unit.run_to(kCharacter - 1).has_value());
  CHECK(unit.run_to(kCharacter) == 0x41);
  CHECK((unit.status() & (kSendReady | kSendEmpty)) == kSendReady);
  CHECK(unit.run_to(2 * kCharacter) == 0x42);
  CHECK((unit.status() & kSendEmpty) != 0);

  REQUIRE(unit.can_receive(0));
  unit.receive(0x55, 0);
  CHECK_FALSE(unit.can_receive(kCharacter - 1));
  CHECK((unit.status() & kReceived) != 0);
  CHECK(unit.read_data() == 0x55);
  CHECK_FALSE(unit.received());
}

TEST_CASE("PX-4: both machines start and take keys, and the switch keeps the memory", "[px4][local]") {
  for (const char* model : {"PX4", "PX4+"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("px4", model);
      machine.run(700);
      CHECK(machine.lit_pixels() > 200);
      CHECK_FALSE(machine.session().core().counters().is_lag);
      machine.press({"On/Off"}, 6, 200);
      CHECK(machine.lit_pixels() == 0);
      machine.press({"On/Off"}, 6, 400);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("PX-4: a run repeats from a saved state", "[px4][local]") {
  TestMachine machine("px4", "PX4+", {{"drives", std::string("tf20")}});
  cores::testing::check_controls(machine);
  cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    return frame % 10 < 5 ? std::vector<std::string>{"Key Return"} : std::vector<std::string>{};
  });
}
