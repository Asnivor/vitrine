// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Polycorp Poly: it starts and asks its server for the system, which comes from the server's disk over the network;
// the development model starts from its own drives; and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "oddities/software/poly1";
const std::filesystem::path kSmallDisks = cores::testing::kLocalData / "oddities/software/polydev";

// Both teletext pages, a line a row.
std::string screen_text(TestMachine& machine) {
  constexpr int kPage = 0x400;
  constexpr int kColumns = 40;
  constexpr int kRows = 24;
  std::string text;
  for (int page = 0; page < 2; ++page) {
    for (int row = 0; row < kRows; ++row) {
      for (int column = 0; column < kColumns; ++column) {
        const auto address = static_cast<std::uint16_t>(page * kPage + row * kColumns + column);
        const int code = machine.peek(address, "Teletext") & 0x7F;
        text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
      }
      text += '\n';
    }
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen_text(machine).find(text) != std::string::npos; }

} // namespace

TEST_CASE("Poly: every model starts (local)", "[poly1]") {
  for (const char* model : {"poly1", "poly1-34", "poly2", "poly2-30", "polydev"}) {
    CAPTURE(model);
    TestMachine machine("poly1", model);
    machine.run(250);
    INFO(screen_text(machine));
    CHECK(screen_text(machine).find_first_not_of(" \n") != std::string::npos);
    CHECK(machine.lit_pixels() > 100);
  }
}

TEST_CASE("Poly: the system comes over the network (local)", "[poly1]") {
  struct System {
    const char* model;
    const char* disk;
  };
  for (const System& system :
       {System{"poly1", "demo.dsk"}, System{"poly2-30", "Poly_Operating_System_Disk_Version_3_0_Poly2.dsk"}}) {
    CAPTURE(system.model, system.disk);
    TestMachine machine("poly1", system.model);
    machine.insert_file("disk1", kDisks / system.disk);
    machine.run(600);
    INFO(screen_text(machine));
    CHECK(shows(machine, "Press Any Key"));
    machine.type("A");
    machine.run(2400);
    INFO(screen_text(machine));
    CHECK(shows(machine, "Enter date")); // the system from the server; without one it says STANDALONE
    // what the server has read is in its memory
    int filled = 0;
    for (int address = 0; address < 0xE000; ++address) {
      filled += machine.peek(static_cast<std::uint16_t>(address), "Proteus RAM") != 0 ? 1 : 0;
    }
    CHECK(filled > 2000);
  }
}

// The later ROM asks for initials and a password first; these disks take any and none.
TEST_CASE("Poly: a user logs on to the later system (local)", "[poly1]") {
  TestMachine machine("poly1", "poly1-34");
  machine.insert_file("disk1", kDisks / "games_version_2.dsk");
  machine.run(600);
  INFO(screen_text(machine));
  CHECK(shows(machine, "Type Your INITIALS"));
  machine.type("A\n");
  machine.run(200);
  CHECK(shows(machine, "Type Your PASSWORD"));
  machine.type("\n");
  machine.run(1500);
  INFO(screen_text(machine));
  CHECK(shows(machine, "Enter date"));
}

TEST_CASE("Poly: the development model reads its own drives (local)", "[poly1]") {
  TestMachine machine("poly1", "polydev");
  machine.insert_file("disk1", kSmallDisks / "polysys5.dsk");
  machine.run(600);
  machine.type("A\n");
  machine.run(200);
  machine.type("\n");
  machine.run(700);
  INFO(screen_text(machine));
  CHECK(shows(machine, "WP-SAFLEX"));
}

TEST_CASE("Poly: states replay (local)", "[poly1]") {
  TestMachine machine("poly1", "poly1");
  machine.insert_file("disk1", kDisks / "PolyNetSys.dsk");
  machine.run(300);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 10 ? std::vector<std::string>{frame % 40 < 20 ? "Key A" : "Key Enter"}
                           : std::vector<std::string>{};
  });
}

TEST_CASE("Poly: every control answers (local)", "[poly1]") {
  TestMachine machine("poly1", "poly1");
  cores::testing::check_controls(machine);
}
