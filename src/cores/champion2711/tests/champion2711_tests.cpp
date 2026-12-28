// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "unichamp/unpacked";

// The table's six lines of thirteen characters, with # for a card and @ for a block.
std::string table(TestMachine& machine) {
  static constexpr char kCharacters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ+    .!\"#$%&'()*+,-./0123456789TJQKo?";
  std::string out;
  for (std::uint16_t address = 0x48; address < 0x96; ++address) {
    const std::uint8_t value = machine.peek(address, "RAM");
    out += value < 0x40 ? kCharacters[value] : value < 0x80 ? '#' : '@';
  }
  return out;
}
bool shows(TestMachine& machine, const std::string& text) { return table(machine).find(text) != std::string::npos; }

} // namespace

TEST_CASE("Champion 2711: the console's own blackjack deals (real ROM)", "[champion2711]") {
  TestMachine machine("champion2711", "");
  machine.run(120);
  CHECK(shows(machine, "BJ"));
  CHECK(shows(machine, "BC?"));
  machine.press({"P1 Yes"}, 6, 120);
  CHECK(shows(machine, " PLAYER"));
  for (int step = 0; step < 5; ++step) {
    machine.press({"P1 Yes"}, 6, 60);
  }
  machine.run(140);
  CHECK(shows(machine, "#"));
  machine.press({"Reset"}, 4, 120);
  CHECK(shows(machine, "BJ"));
}

TEST_CASE("Champion 2711: the four cartridges start (local)", "[champion2711]") {
  for (const char* name : {"pac-02.bin", "pac-03.bin", "pac-04.bin", "pac-05.bin"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("champion2711", "");
      machine.run(120);
      const auto own = machine.picture();
      machine.insert_file("cartridge", kCartridges / name);
      machine.run(130);
      CHECK(machine.rows_changed(own) > 5);
      CHECK(machine.lit_pixels() > 20);
    }
  }
}

TEST_CASE("Champion 2711: a game replays from a state (real ROM)", "[champion2711]") {
  TestMachine machine("champion2711", "");
  check_replay(machine, 400, [](int frame) {
    return frame % 60 < 5 ? std::vector<std::string>{"P1 Yes"} : std::vector<std::string>{};
  });
}
