// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PV-1000 with its cartridges (local). Its own test ROM is in tests/roms/pv1000.

#include "cores/pv1000/gate_array.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::pv1000::GateArray;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/pv1000/unpacked";

} // namespace

TEST_CASE("PV-1000: the gate array keeps the bus while it draws and asks for the processor in between", "[pv1000]") {
  const std::array<std::uint8_t, 0x800> ram{};
  GateArray chip(ram);
  chip.read_pattern = [](std::size_t /*address*/) { return std::uint8_t{0}; };
  chip.write(4, 3);
  int held = 0;
  int scans = 0;
  int frame_ends = 0;
  for (int tick = 0; tick < GateArray::kFrameTicks; ++tick) {
    chip.run_to(tick);
    held += chip.holds_bus(tick) ? 1 : 0;
    if ((chip.requests() & 1) != 0) {
      ++frame_ends;
      chip.write(5, 0);
    }
    if ((chip.requests() & 2) != 0) {
      ++scans;
      chip.take_scan_request();
    }
  }
  CHECK(held == 192 * 248 * 4);
  CHECK(scans == 16);
  CHECK(frame_ends == 1);
}

TEST_CASE("PV-1000: the cartridges start and take their controls", "[pv1000]") {
  for (const char* name : {"amidar", "digdug", "dirtychm", "excitemj", "fightbug", "naugtboy", "pachiufo", "pooyan",
                           "scobra", "spcpanic", "turpin", "tutankhm", "warpwarp"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("pv1000", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("PV-1000: the same after going back to a state", "[pv1000][determinism]") {
  TestMachine machine("pv1000", "");
  machine.insert_file("cartridge", kCartridges / "digdug.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 B1"};
  });
}
