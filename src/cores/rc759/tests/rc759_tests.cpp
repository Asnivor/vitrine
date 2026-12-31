// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RC759 Piccoline: its self-test, Concurrent CP/M-86 and a menu from a disk, and replay. With
// Regnecentralen's ROMs and disks, which stay local.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "rc759" / "disks";

// Whether the words that the display chip reads hold this text: a character's code is a word's low byte.
bool shows(TestMachine& machine, std::string_view wanted) {
  const auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  const std::uint64_t last = memory->size() - wanted.size() * 2;
  for (std::uint64_t at = 0; at < last; at += 2) {
    std::size_t same = 0;
    while (same < wanted.size() && memory->peek(at + same * 2) == static_cast<std::uint8_t>(wanted[same]) &&
           memory->peek(at + same * 2 + 1) < 0x80) {
      ++same;
    }
    if (same == wanted.size()) {
      return true;
    }
  }
  return false;
}
bool wait_for(TestMachine& machine, std::string_view wanted, int seconds) {
  for (int second = 0; second < seconds; ++second) {
    if (shows(machine, wanted)) {
      return true;
    }
    machine.run(50);
  }
  return false;
}

} // namespace

TEST_CASE("RC759: the self-test, and then it waits for a disk (local)", "[rc759][local]") {
  for (const char* model : {"type2", "type1"}) {
    for (const char* monitor : {"22", "15"}) {
      INFO(model << " " << monitor);
      TestMachine machine("rc759", "", {{"model", model}, {"monitor", monitor}});
      CHECK(wait_for(machine, "LOADMEDIUM", 40));
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("RC759: Concurrent CP/M-86 starts from Regnecentralen's demonstration disk with its menu (local)",
          "[rc759][local]") {
  TestMachine machine("rc759", "");
  machine.insert_file("drive_a", kDisks / "30002663.img");
  REQUIRE(wait_for(machine, "Eksempler", 90));
  machine.press({"Key Enter"}, 4, 4); // the first line of the menu, COMAL-80
  CHECK(wait_for(machine, "med grafik", 20));
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{frame % 40 < 20 ? "Key B" : "Key Esc"} : std::vector<std::string>{};
  });
}

TEST_CASE("RC759: 77-track and 80-track sector disks keep their geometry", "[rc759]") {
  TestMachine machine("rc759", "");
  for (const int cylinders : {77, 80}) {
    const std::size_t bytes = static_cast<std::size_t>(cylinders) * 2 * 8 * 1024;
    std::vector<std::uint8_t> image(bytes, 0);
    const std::size_t last_track = static_cast<std::size_t>(cylinders - 1) * 2 * 8 * 1024 + 8 * 1024;
    image[last_track] = 0xA5;
    machine.insert("drive_a", image, "tracks.img");
    machine.run(120); // a disk takes a moment to arrive
    const auto* disk_info = machine.session().core().service<emu::DiskInfo>();
    REQUIRE(disk_info != nullptr);
    const auto report = disk_info->disk_report(0);
    REQUIRE(report.has_value());
    CHECK(report->cylinders == cylinders);
    CHECK(report->sides == 2);
  }

  CHECK_THROWS_WITH(machine.insert("drive_a", std::vector<std::uint8_t>(1310721), "wrong.img"),
                    "This isn't the size of any PC disk, nor an image of a kind that is known.");
}

TEST_CASE("RC759 records what a program writes to the tape (local)", "[rc759][tape][local]") {
  TestMachine machine("rc759", "");
  auto* deck = machine.session().core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  machine.insert("tape", deck->blank_tape().value().image, "blank.csw");
  machine.run(1500); // its own test of the memory
  // Timer 0 as a square wave (its input is the picture's vertical sync, which would stop it otherwise), then the 8255's
  // lines for the tape and its motor.
  const std::vector<std::uint8_t> program = {
      0xFA,                                     // CLI
      0xB8, 0x00, 0x04, 0xBA, 0x52, 0xFF, 0xEF, // both counts 400h
      0xBA, 0x54, 0xFF, 0xEF,                   //
      0xB8, 0x13, 0xC0, 0xBA, 0x56, 0xFF, 0xEF, // on, continuous, alternating, retriggered
      0xB0, 0x01, 0xE6, 0x76,                   // the output
      0xB0, 0x02, 0xE6, 0x76,                   // the motor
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
  machine.run(100);
  machine.press({"Stop Tape"});
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
  REQUIRE(written.has_value());
  const auto blocks = devices::read_csw(written->image);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].periods.size() > 1000); // about 730 Hz for two seconds
}
