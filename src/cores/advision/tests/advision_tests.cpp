// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Adventure Vision's mirror by itself, and the console with its cartridges, which are local. Our test ROMs
// (tests/roms/advision) cover the rest without.

#include "cores/advision/mirror.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::advision::Mirror;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/advision/titles/advision";

int lit(const std::uint32_t* pixels) {
  const auto count = static_cast<std::ptrdiff_t>(Mirror::kWidth) * Mirror::kHeight;
  return static_cast<int>(std::count_if(pixels, pixels + count, [](std::uint32_t p) { return (p & 0xFF0000) != 0; }));
}

} // namespace

TEST_CASE("Adventure Vision: the latches reach the lights with the strobe, and go out late", "[advision]") {
  constexpr int kMicrosecond = Mirror::kMicrosecond;
  Mirror mirror;
  mirror.power_on();
  mirror.start_turn(0);
  CHECK(mirror.pulse(99 * kMicrosecond));
  CHECK_FALSE(mirror.pulse(100 * kMicrosecond));
  mirror.control(0xA0, 0); // the topmost lights
  mirror.data(0x7F);       // the first of them
  mirror.control(0x00, 0);
  mirror.show_until(200 * kMicrosecond);
  mirror.draw();
  CHECK(lit(mirror.pixels()) == 0);
  mirror.control(0x10, 200 * kMicrosecond);
  mirror.show_until(400 * kMicrosecond);
  mirror.control(0x00, 400 * kMicrosecond); // off, 39 microseconds from now
  mirror.show_until(2000 * kMicrosecond);
  mirror.draw();
  CHECK(lit(mirror.pixels()) == 12 * (Mirror::kLight - 1));
  const auto* second_line = mirror.pixels() + Mirror::kWidth;
  CHECK((second_line[9] & 0xFF0000) == 0);
  CHECK((second_line[10] & 0xFF0000) != 0);
  CHECK((second_line[21] & 0xFF0000) != 0);
  CHECK((second_line[22] & 0xFF0000) == 0);
}

TEST_CASE("Adventure Vision: every cartridge shows a picture and answers", "[advision]") {
  struct Title {
    const char* folder;
    const char* file;
  };
  for (const Title& title :
       {Title{"defender", "defender.bin"}, Title{"turtles", "turtles.bin"}, Title{"scobra", "supcobra.bin"},
        Title{"spacefrc", "spcforce.bin"}, Title{"codered", "code_red_final_looped.bin"}}) {
    DYNAMIC_SECTION(title.folder) {
      TestMachine machine("advision", "");
      machine.insert_file("cartridge", kCartridges / title.folder / title.file);
      REQUIRE(machine.run_until([&] { return lit(machine.picture().data()) > 200; }, 300));
      const auto before = machine.picture();
      int changed = 0; // some look at their buttons only between two pictures, and then for the fourth
      for (int turn = 0; turn < 12 && changed <= 4; ++turn) {
        machine.press({"P1 Button " + std::to_string(4 - turn % 4)}, 40, 60);
        changed = std::max(changed, machine.rows_changed(before));
      }
      CHECK(changed > 4);
    }
  }
}

TEST_CASE("Adventure Vision: the same after going back to a state", "[advision][determinism]") {
  TestMachine machine("advision", "");
  machine.insert_file("cartridge", kCartridges / "defender/defender.bin");
  cores::testing::check_replay(machine, 600, [](int frame) {
    return frame % 30 < 10 ? std::vector<std::string>{"P1 Button " + std::to_string(frame / 30 % 4 + 1)}
                           : std::vector<std::string>{"P1 Right"};
  });
}
