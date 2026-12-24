// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Philips's :YES: the BIOS starts with every memory and monitor, DOS Plus starts from its disk and answers the
// keyboard, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDosPlus = cores::testing::kLocalData / "philips-yes/dosplus/dosplus.img";

// The characters of the last 64K, where the picture's text is: each has its attribute after it.
std::string screen_memory(TestMachine& machine) {
  const auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  std::string text;
  for (std::uint64_t address = ram->size() - 0x10000; address < ram->size(); address += 2) {
    text += static_cast<char>(ram->peek(address));
  }
  return text;
}

} // namespace

TEST_CASE(":YES starts without a disk (local)", "[yes][local]") {
  for (const char* memory : {"128", "256", "640"}) {
    for (const char* monitor : {"colour", "mono", "composite", "scart"}) {
      DYNAMIC_SECTION(memory << "K, " << monitor) {
        TestMachine machine("yes", "yes", {{"memory", std::string(memory)}, {"monitor", std::string(monitor)}});
        machine.run(1000);
        CHECK(machine.lit_pixels() > 300);
      }
    }
  }
}

TEST_CASE(":YES starts DOS Plus and answers its keyboard (local)", "[yes][local]") {
  TestMachine machine("yes", "yes");
  machine.insert_file("drive_a", kDosPlus);
  // The disk's program for making a system disk goes on only when this one is protected.
  machine.session().set_write_protected(machine.slot("drive_a"), true);
  machine.run(2500);
  CHECK(machine.session().core().service<emu::DriveActivity>()->drives().front().steps > 5);
  CHECK(screen_memory(machine).find("Put an EMPTY DISK into drive B and press any key") != std::string::npos);
  CHECK(screen_memory(machine).find("Reading master disk") == std::string::npos);
  machine.type(" ", 6, 6);
  machine.run(500);
  CHECK(screen_memory(machine).find("Reading master disk") != std::string::npos);
}

TEST_CASE(":YES states replay (local)", "[yes][local]") {
  TestMachine machine("yes", "yes");
  machine.insert_file("drive_a", kDosPlus);
  machine.run(400);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 6 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE(":YES controls are bound (local)", "[yes][local]") {
  TestMachine machine("yes", "yes");
  cores::testing::check_controls(machine);
}
