// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The RM Nimbus: every BIOS shows its picture, MS-DOS starts from a disk and answers the keyboard, the settings memory
// keeps what it is given, prints through the 6522, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "nimbus";
const std::filesystem::path kDos = kSoftware / "welcome/ms-dos3.10.dsk";

} // namespace

TEST_CASE("RM Nimbus BIOSes start (local)", "[nimbus][local]") {
  for (const char* bios : {"1.25a", "1.31a", "1.32c", "1.32d", "1.32f", "1.40d"}) {
    DYNAMIC_SECTION(bios) {
      TestMachine machine("nimbus", "pc-186", {{"bios", std::string(bios)}});
      machine.run(400);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("RM Nimbus memory sizes start (local)", "[nimbus][local]") {
  for (const char* size : {"128", "256", "384", "512", "640", "1024", "1536"}) {
    DYNAMIC_SECTION(size) {
      TestMachine machine("nimbus", "pc-186", {{"memory", std::string(size)}});
      machine.run(400);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("RM Nimbus starts MS-DOS and answers its keyboard (local)", "[nimbus][local]") {
  TestMachine machine("nimbus", "pc-186");
  machine.insert_file("drive_a", kDos);
  machine.run(3000);
  const auto before = machine.picture();
  machine.type("DIR\n");
  machine.run(300);
  CHECK(machine.rows_changed(before) > 30); // more than a cursor
}

TEST_CASE("RM Nimbus: MS-DOS prints (local)", "[nimbus][local][printer]") {
  TestMachine machine("nimbus", "pc-186");
  machine.insert_file("drive_a", kSoftware / "tosec/runpc186.dsk");
  machine.run(3000);
  for (int question = 0; question < 2; ++question) { // the date and the time
    machine.type("\n");
    machine.run(100);
  }
  machine.run(100);
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  machine.type("ECHO HELLO");
  machine.press_shifted("Key Shift", "Key .");
  machine.type("PRN");
  std::string text;
  for (int frame = 0; frame < 600; ++frame) {
    frame < 4 ? machine.press({"Key Enter"}, 1, 0) : machine.run(1);
    const auto printed = printer->printed();
    text.append(printed.begin(), printed.end());
  }
  CHECK(text == "hello\r\n");
}

TEST_CASE("RM Nimbus states replay (local)", "[nimbus][local]") {
  TestMachine machine("nimbus", "pc-186");
  machine.insert_file("drive_a", kDos);
  machine.run(300);
  cores::testing::check_replay(machine, 600, [](int frame) {
    return frame % 20 < 4 ? std::vector<std::string>{"Key D", "P1 Up"} : std::vector<std::string>{};
  });
}

TEST_CASE("RM Nimbus controls are bound (local)", "[nimbus][local]") {
  TestMachine machine("nimbus", "pc-186");
  cores::testing::check_controls(machine);
}

TEST_CASE("RM Nimbus keeps its settings memory (local)", "[nimbus][local]") {
  TestMachine machine("nimbus", "pc-186");
  auto* saved = machine.session().core().service<emu::SaveRam>();
  REQUIRE(saved != nullptr);
  const auto original = saved->save_ram();
  REQUIRE(original.size() == 32);
  auto changed = original;
  changed[5] = static_cast<std::uint8_t>(~changed[5]);
  saved->load_save_ram(changed);
  CHECK(saved->save_ram() == changed);
  // What isn't a settings memory leaves the one the machine was delivered with.
  saved->load_save_ram(std::vector<std::uint8_t>(3));
  CHECK(saved->save_ram() == original);
}
