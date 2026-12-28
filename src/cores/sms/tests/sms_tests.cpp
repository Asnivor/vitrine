// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mark III and the Master System with their cartridges and their ROMs (local). Their own test cartridge is in
// tests/roms/sms.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/sms/unpacked";
const TestMachine::Sync kNoRom = {{"bios", std::string("None")}};

} // namespace

TEST_CASE("Master System: a cartridge of each board starts", "[sms]") {
  // Sega's own, without banks, with RAM; Codemasters'; the Korean ones; the collections
  for (const char* name : {"sonic.ic1", "alexkidd.bin", "pstar.ic2", "ultima4.ic1", "fantdizz.bin", "micromac.bin",
                           "sangoku3.bin", "wonsiin.bin", "f1spirit.bin", "nemesis.bin", "janggun.bin", "hicom3a.sms",
                           "game188.bin", "4pak.bin", "fatetris.bin", "supcol.sms"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("sms", "gamboy", kNoRom);
      machine.insert_file("cartridge", kCartridges / name);
      machine.run(500);
      const auto before = machine.picture();
      const auto lit = machine.lit_pixels();
      machine.press({"P1 B1"}, 10, 200);
      machine.press({"P1 B1"}, 10, 300);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000); // some are black between two pictures at either time
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Master System: each console starts by its own ROM", "[sms]") {
  for (const char* model : {"sms", "sms_pal", "sms2", "sms2_pal", "sms_jp", "gamboy", "gamboy2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("sms", model);
      machine.run(400);
      CHECK(machine.lit_pixels() > 500); // it asks for a cartridge, or has a game
      // the western ones take no cartridge without the mark that only theirs have
      const bool western = std::string_view(model).starts_with("sms") && std::string_view(model) != "sms_jp";
      machine.insert_file("cartridge", kCartridges / (western ? "alexkidd.bin" : "alexkidd_3.ic1"));
      machine.run(700);
      const auto before = machine.picture();
      machine.press({"P1 B1"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Master System: the same after going back to a state", "[sms][determinism]") {
  TestMachine machine("sms", "mark3");
  machine.insert_file("cartridge", kCartridges / "outrun.ic1");
  cores::testing::check_replay(machine, 1200, [](int frame) {
    return frame % 90 < 8 ? std::vector<std::string>{"P1 B1"} : std::vector<std::string>{"P1 Right", "P1 B2"};
  });
}
