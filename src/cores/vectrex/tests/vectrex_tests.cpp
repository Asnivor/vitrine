// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Vectrex: its analogue board by itself, and Mine Storm and the cartridges with the real ROM (local).

#include "cores/shared/tests/test_machine.h"
#include "cores/vectrex/beam.h"
#include "cores/vectrex/imager.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using cores::vectrex::Beam;
using cores::vectrex::Imager;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/vectrex/unpacked";

} // namespace

TEST_CASE("Vectrex: the beam goes as fast as the converter says, and late", "[vectrex]") {
  Beam beam;
  Beam::Drive drive;
  drive.strength = 100;
  drive.x = 50;
  drive.y = -20;
  drive.ramp = true;
  for (int cycle = 0; cycle < 100; ++cycle) {
    beam.tick(drive, true, 0);
  }
  drive.ramp = false;
  for (int cycle = 0; cycle < 50; ++cycle) {
    beam.tick(drive, true, 0);
  }
  CHECK(beam.x() == 5000);
  CHECK(beam.y() == -2000);
  // Its strength comes late as well, but not its blanking: a line, and then a spot where it stopped
  beam.tick(drive, false, 0);
  REQUIRE(beam.finished().strokes.size() == 2);
  const auto& line = beam.finished().strokes[0];
  CHECK((line.x0 == 0 && line.y0 == 0 && line.x1 == 5000 && line.y1 == -2000));
  CHECK(line.light == 100 * 100);
  const auto& spot = beam.finished().strokes[1];
  CHECK((spot.x0 == 5000 && spot.x1 == 5000));
  CHECK(spot.light == 37 * 100);

  drive.zero = true;
  for (int cycle = 0; cycle < 14; ++cycle) {
    beam.tick(drive, false, 0);
  }
  CHECK((beam.x() == 0 && beam.y() == 0));
}

TEST_CASE("Vectrex: the 3D Imager's wheel comes to speed and turns past its hole", "[vectrex]") {
  Imager imager;
  imager.reset();
  constexpr int kSecond = 1'500'000;
  for (int cycle = 0; cycle < 20 * kSecond; ++cycle) {
    imager.tick(true);
  }
  int holes = 0;
  bool before = imager.at_hole();
  for (int cycle = 0; cycle < kSecond; ++cycle) {
    imager.tick(true);
    holes += imager.at_hole() && !before ? 1 : 0;
    before = imager.at_hole();
  }
  CHECK(holes >= 27); // 10 / 0.35 at most
  CHECK(holes <= 29);
  for (int cycle = 0; cycle < 100 * kSecond; ++cycle) {
    imager.tick(false);
  }
  CHECK_FALSE(imager.at_hole());
}

TEST_CASE("Vectrex: Mine Storm and the cartridges start and take their controls", "[vectrex]") {
  for (const char* name : {"", "minestrm", "armora", "scramble", "spike", "webwarp", "starhawk"}) {
    DYNAMIC_SECTION((*name != '\0' ? name : "built in")) {
      TestMachine machine("vectrex", "gce");
      if (*name != '\0') {
        machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      }
      machine.run(500);
      CHECK(machine.lit_pixels() > 1000);
      int changed = 0;
      for (int turn = 0; turn < 12 && changed <= 40; ++turn) {
        const auto before = machine.picture();
        machine.press({"P1 Button 4", "P1 Right"}, 10, 40);
        changed = std::max(changed, machine.rows_changed(before));
      }
      CHECK(changed > 40);
    }
  }
}

TEST_CASE("Vectrex: the same after going back to a state", "[vectrex][determinism]") {
  const std::string second = GENERATE("panel", "imager", "light_pen");
  DYNAMIC_SECTION(second) {
    TestMachine machine("vectrex", "gce", {{"second_socket", second}});
    cores::testing::check_replay(machine, 900, [](int frame) {
      return frame % 50 < 8 ? std::vector<std::string>{"P1 Button 4"}
                            : std::vector<std::string>{"P1 Left", "P1 Button 3"};
    });
  }
}
