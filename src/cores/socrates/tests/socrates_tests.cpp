// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Socrates with its ROMs and cartridges (local). Its own test ROM is in tests/roms/socrates.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/socrates";

} // namespace

TEST_CASE("Socrates: every console comes to its menu, and goes on from there", "[socrates]") {
  for (const char* model : {"socrates", "socrates_pal", "saitout", "weiss"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("socrates", model);
      machine.run(1200);
      const auto before = machine.picture();
      machine.press({"Key Enter"}, 6, 300);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Socrates: each cartridge starts", "[socrates]") {
  constexpr std::array<std::pair<const char*, const char*>, 8> kFiles = {{{"amazes", "27-5050-00.u1"},
                                                                          {"aworld", "27-5013-00-0.u1"},
                                                                          {"cad", "27-5044-00-0.u1"},
                                                                          {"facts", "27-5001-00-0.u1"},
                                                                          {"gwizard", "lh531a34.u1"},
                                                                          {"hodgepod", "27-5014-00-0.u1"},
                                                                          {"memmania", "27-5002-00-0.u1"},
                                                                          {"state", "27-5045-00-0.u1"}}};
  TestMachine without("socrates", "socrates");
  without.run(1200);
  const auto menu = without.picture();
  for (const auto& [folder, file] : kFiles) {
    DYNAMIC_SECTION(folder) {
      TestMachine machine("socrates", "socrates");
      machine.insert_file("cartridge", kCartridges / folder / file);
      machine.run(1200);
      CHECK(machine.rows_changed(menu) > 8);
    }
  }
}

TEST_CASE("Socrates: the same after going back to a state", "[socrates][determinism]") {
  TestMachine machine("socrates", "socrates");
  cores::testing::check_replay(machine, 1500, [](int frame) {
    return frame % 200 < 6     ? std::vector<std::string>{"Key Enter"}
           : frame % 200 > 150 ? std::vector<std::string>{"P1 Down"}
                               : std::vector<std::string>{};
  });
}

TEST_CASE("Socrates: the speech module talks as the title comes up", "[socrates]") {
  // With the console's own voices turned down, only the module is heard.
  const auto loud_frames = [](const char* model, bool speech) {
    TestMachine machine("socrates", model, {{"speech", speech}});
    auto settings = machine.session().settings();
    settings.set("volume", std::int64_t{0});
    machine.session().put_settings(settings);
    int loud = 0;
    for (int frame = 0; frame < 1800; ++frame) {
      machine.run(1);
      const auto samples = machine.session().core().audio().samples;
      loud += std::ranges::any_of(samples, [](std::int16_t sample) { return std::abs(sample) > 2000; }) ? 1 : 0;
    }
    return loud;
  };
  for (const char* model : {"socrates", "weiss"}) {
    DYNAMIC_SECTION(model) {
      const int quiet = loud_frames(model, false); // outside the CHECK: it skips without firmware
      CHECK(quiet == 0);
      const int loud = loud_frames(model, true);
      CHECK(loud > 60);
      CHECK(loud < 1200); // it speaks, and stops
    }
  }
}
