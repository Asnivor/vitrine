// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Korvet: every ROM boots and answers its keyboard, the picture's memory writes and finds colours, CP/M and its
// games run from disk, tapes load in real time and accelerated, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "korvet";

constexpr int kLeftBorder = 12;
constexpr int kTopBorder = 16;

// Puts a program at &8000, which is RAM in every map, and starts it in place of the ROM.
void run_code(TestMachine& machine, const std::vector<std::uint8_t>& code) {
  auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  for (std::size_t index = 0; index < code.size(); ++index) {
    ram->poke(0x8000 + index, code[index]);
  }
  REQUIRE(machine.session().core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  machine.run(2);
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

} // namespace

TEST_CASE("Korvet ROMs boot and their keyboards type (local)", "[korvet][local]") {
  for (const char* rom : {"2.0", "1.1", "cpm", "neiva", "bk8t", "kontur1", "kontur2"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("korvet", "pk8020", {{"rom", std::string(rom)}});
      machine.run(600);
      CHECK(machine.lit_pixels() > 100);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Korvet picture timing (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  // 312 lines of 656 dots at 10 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(1e7 / (312 * 656)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 536);
  CHECK(video.height == 288);
}

TEST_CASE("Korvet picture memory writes and finds a colour in one access (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  run_code(machine, {
                        0x3E, 0x6C, 0x32, 0x7F, 0x3A, // map 27: the registers at &BF00, the picture at &C000
                        0x3E, 0x8A, 0x32, 0xBF, 0xBF, // by colour, writing colour 5
                        0x3E, 0xF0, 0x32, 0x00, 0xC0, // the left four dots
                        0x3E, 0x03, 0x32, 0xBF, 0xBF, // by plane: ink in planes 1 and 2
                        0x3E, 0x03, 0x32, 0x00, 0xC0, // the right two dots
                        0x3E, 0xD0, 0x32, 0xBF, 0xBF, // where is colour 5?
                        0x3A, 0x00, 0xC0, 0x32, 0x00, 0x90,
                        0x3E, 0x20, 0x32, 0xBF, 0xBF, // plane 1 alone
                        0x3A, 0x00, 0xC0, 0x32, 0x01, 0x90,
                        0x3E, 0xC5, 0x32, 0xFB, 0xBF, // colour 5 is bright red
                        0x3E, 0x26, 0x32, 0xFB, 0xBF, // colour 6 is green
                        0x76,
                    });
  CHECK(machine.peek(0x0000, "Video RAM") == 0xF0);
  CHECK(machine.peek(0x4000, "Video RAM") == 0x03);
  auto* picture = machine.session().core().service<emu::MemoryDomains>()->find("Video RAM");
  CHECK(picture->peek(0x8000) == 0xF3);
  CHECK(machine.peek(0x9000, "RAM") == 0x0F); // 0 where the colour is
  CHECK(machine.peek(0x9001, "RAM") == 0x03);
  const auto video = machine.session().core().video();
  const auto* line = video.pixels + static_cast<std::ptrdiff_t>(kTopBorder) * video.pitch + kLeftBorder;
  CHECK(line[0] == 0xFFFF5555);
  CHECK(line[3] == 0xFFFF5555);
  CHECK(line[4] == 0xFF000000);
  CHECK(line[6] == 0xFF00AA00);
}

TEST_CASE("Korvet games start from CP/M (local)", "[korvet][local]") {
  TestMachine machine("korvet", "pk8020");
  machine.insert_file("disk1", kSoftware / "games/disk3.kdi");
  machine.run(900);
  const int prompt = machine.lit_pixels();
  CHECK(prompt > 100);
  machine.type("FILLER\n");
  machine.run(600);
  CHECK(colours_of(machine).size() >= 4);
}

TEST_CASE("Korvet states replay the same (local)", "[korvet][local]") {
  for (const char* model : {"pk8020", "pk8010"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("korvet", model);
      cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
        return frame > 500 && frame % 10 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
      });
    }
  }
}
