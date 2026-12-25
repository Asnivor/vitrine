// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Husky and the Hunters: the serial cable's bits both ways, and the machines themselves with their own ROMs.

#include "cores/husky/serial.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::husky::FileSender;
using cores::husky::SerialListener;
using cores::testing::TestMachine;

} // namespace

TEST_CASE("Husky: a file goes over the serial line bit by bit", "[husky]") {
  constexpr int kClock = 48'000;
  constexpr int kBaud = 4800;
  const std::vector<std::uint8_t> file = {0xF1, 0x00, 0x5A, 0xFF};
  FileSender sender(kClock, kBaud);
  sender.send();
  CHECK_FALSE(sender.sending()); // nothing to send
  sender.insert(file);
  CHECK(sender.attached());
  CHECK(sender.level());
  sender.send();
  SerialListener listener;
  std::vector<std::uint8_t> heard;
  for (int clock = 0; clock < 600; ++clock) {
    sender.tick();
    listener.set_level(sender.level(), kClock / kBaud);
    if (const auto byte = listener.tick()) {
      heard.push_back(*byte);
    }
  }
  CHECK(heard == file);
  CHECK_FALSE(sender.sending());
  CHECK(sender.level());
}

TEST_CASE("Husky: every version of the system starts (local)", "[husky][local]") {
  struct Version {
    const char* model;
    const char* rom;
  };
  constexpr Version kVersions[] = {{"HUSKY", "HC19JUL"}, {"HUSKY", "HS19JUL"}, {"HUSKY", "HC03JUN"}, {"HUNTER", "9G06h"},
                                   {"HUNTER", "9G+"},   {"HUNTER2", "9G08h"}};
  for (const auto& [model, rom] : kVersions) {
    DYNAMIC_SECTION(model << " " << rom) {
      TestMachine machine("husky", model, {{"rom", std::string(rom)}});
      cores::testing::check_controls(machine);
      machine.run(400);
      CHECK(machine.lit_pixels() > 100);
      const auto before = machine.picture();
      machine.press({"Key Enter"}, 6, 100);
      CHECK(machine.rows_changed(before) > 0);
    }
  }
}

TEST_CASE("Husky: states replay while a file comes in (local)", "[husky][local]") {
  TestMachine machine("husky", "HUNTER2");
  machine.insert("serial", std::vector<std::uint8_t>(2000, 0x41), "a.txt");
  machine.run(300);
  cores::testing::check_replay(machine, 240, [](int frame) -> std::vector<std::string> {
    if (frame == 5) {
      return {"Send File"};
    }
    return frame % 30 < 5 ? std::vector<std::string>{"Key Enter"} : std::vector<std::string>{};
  });
}

TEST_CASE("Husky: the batteries keep the memory, and PWR turns it off and on (local)", "[husky][local]") {
  TestMachine machine("husky", "HUNTER2");
  machine.run(400);
  const auto kept = machine.session().save_ram();
  REQUIRE(kept.has_value());
  TestMachine again("husky", "HUNTER2");
  again.session().load_save_ram(*kept);
  CHECK((again.session().save_ram() == kept));
  machine.press({"Key Enter"}, 6, 100); // the menu: the first picture, which is graphics, goes with the power
  machine.press({"Key Power"}, 25, 100);
  CHECK(machine.lit_pixels() == 0);
  machine.press({"Key Power"}, 25, 300);
  CHECK(machine.lit_pixels() > 100);
}
