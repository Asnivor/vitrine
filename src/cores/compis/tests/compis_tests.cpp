// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// TeleNova's Compis: every ROM shows its picture, iRMX and MS-DOS start from their disks and answer the keyboard, and
// states replay.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "compis";
const std::filesystem::path kSystem = kSoftware / "system2/compissys2.img";
const std::filesystem::path kDos = kSoftware / "msdos32/compismsdos.img";

} // namespace

TEST_CASE("Compis ROMs start (local)", "[compis][local]") {
  for (const char* rom : {"2.0", "3.02", "3.03"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("compis", "compis", {{"rom", std::string(rom)}});
      machine.run(600);
      CHECK(machine.lit_pixels() > 200); // ROM 2.0 writes only its name
    }
  }
}

TEST_CASE("Compis II starts with each board and memory (local)", "[compis][local]") {
  for (const char* graphics : {"hrg", "uhrg"}) {
    for (const char* memory : {"256", "512", "768"}) {
      DYNAMIC_SECTION(graphics << " " << memory) {
        TestMachine machine("compis", "compis2",
                            {{"graphics", std::string(graphics)}, {"memory", std::string(memory)}});
        machine.run(600);
        CHECK(machine.lit_pixels() > 300);
      }
    }
  }
}

TEST_CASE("Compis starts its system disk (local)", "[compis][local]") {
  TestMachine machine("compis", "compis");
  machine.insert_file("drive_a", kSystem);
  machine.run(2500);
  CHECK(machine.session().core().service<emu::DriveActivity>()->drives().front().steps > 5);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Compis II starts MS-DOS and answers its keyboard (local)", "[compis][local]") {
  TestMachine machine("compis", "compis2");
  machine.insert_file("drive_a", kDos);
  machine.run(3000);
  const auto before = machine.picture();
  machine.type("DIR\n", 6, 6);
  machine.run(300);
  CHECK(machine.rows_changed(before) > 30); // more than a cursor
}

TEST_CASE("Compis states replay (local)", "[compis][local]") {
  TestMachine machine("compis", "compis2", {{"coprocessor", true}, {"graphics", std::string("uhrg")}});
  machine.insert_file("drive_a", kDos);
  machine.run(400);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 6 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Compis controls are bound (local)", "[compis][local]") {
  TestMachine machine("compis", "compis");
  cores::testing::check_controls(machine);
}

TEST_CASE("Compis cassette records and plays (local)", "[compis][local]") {
  TestMachine machine("compis", "compis");
  auto* tape = machine.session().core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  const auto blank = tape->blank_tape();
  REQUIRE(blank.has_value());
  machine.insert("tape", blank->image, "blank.csw");
  machine.run(1500); // its own test of the memory
  // Timer 0 as a square wave, and the motor.
  const std::vector<std::uint8_t> program = {0xFA,                                     // CLI
                                             0xB8, 0x00, 0x04, 0xBA, 0x52, 0xFF, 0xEF, // both counts 400h
                                             0xBA, 0x54, 0xFF, 0xEF,                   //
                                             0xB8, 0x03, 0xC0, 0xBA, 0x56, 0xFF, 0xEF, // on, continuous, alternating
                                             0xB0, 0x01, 0xBA, 0x00, 0x03, 0xEE,       // the motor
                                             0xEB, 0xFE};
  auto* bus = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t place = 0; place < program.size(); ++place) {
    bus->poke(0x8000 + place, program[place]);
  }
  auto* registers = machine.session().core().service<emu::Debuggable>();
  REQUIRE(registers->set_register("CS", 0x800));
  REQUIRE(registers->set_register("IP", 0));
  machine.press({"Record Tape"});
  REQUIRE(tape->tape_recording());
  machine.run(100);
  machine.press({"Stop Tape"});

  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  CHECK(devices::is_csw(written->image));

  const auto blocks = devices::read_csw(written->image);
  const auto signal = devices::tape_signal(blocks);
  REQUIRE_FALSE(signal.empty());
  CHECK(std::ranges::count_if(signal, [](const devices::SignalRun& run) { return run.level; }) > 0);

  machine.press({"Rewind Tape"});
  machine.press({"Play Tape"});
  machine.run(100);
  CHECK(tape->playing());
  CHECK(tape->position_seconds() > 0.0);
}
