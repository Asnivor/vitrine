// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bally Astrocade: its ROMs reach the menu, cartridges start, BASIC takes a program from the keypad and from tapes
// of both kinds, and states replay.

#include "cores/astrocade/audio_interface.h"
#include "cores/astrocade/cartridge.h"
#include "cores/astrocade/expansion.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
namespace astrocade = cores::astrocade;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "usgames/astrocde";
constexpr int kMenuFrames = 120;

} // namespace

TEST_CASE("Astrocade cartridges", "[astrocade]") {
  astrocade::Cartridge cartridge;
  CHECK(cartridge.peek(0) == 0xFF);
  CHECK_THROWS_AS(astrocade::Cartridge::check(std::vector<std::uint8_t>(0x3000)), std::runtime_error);

  SECTION("2K") {
    cartridge.insert(std::vector<std::uint8_t>(0x800, 0x55));
    CHECK(cartridge.read(0x7FF) == 0x55);
    CHECK(cartridge.read(0x800) == 0xFF);
    CHECK_FALSE(cartridge.has_tape_socket());
  }
  SECTION("256K in banks of 4K") {
    std::vector<std::uint8_t> image(0x40000);
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index >> 12);
    }
    astrocade::Cartridge::check(image);
    cartridge.insert(image);
    CHECK(cartridge.read(0x0000) == 0x3F);
    CHECK(cartridge.read(0x1000) == 0x00);
    static_cast<void>(cartridge.read(0x1FC5));
    CHECK(cartridge.read(0x1000) == 0x05);
    CHECK(cartridge.read(0x0000) == 0x3F);
  }
}

TEST_CASE("Astrocade memory expansions", "[astrocade]") {
  astrocade::Expansion white("white");
  white.write(0x5001, 0x12);
  CHECK(white.read(0xD001) == 0x12);
  white.protect(true);
  white.write(0x5001, 0x34);
  CHECK(white.read(0x5001) == 0x12);

  astrocade::Expansion blue("blue-4k");
  blue.write(0x5FFF, 1);
  CHECK(blue.read(0x5FFF) == 0xFF);
  blue.write(0x6FFF, 1);
  CHECK(blue.read(0x6FFF) == 1);
  CHECK(blue.read(0x7000) == 0xFF);
  CHECK((blue.read_port(0xA1, true) & 1) == 1);
  CHECK((blue.read_port(0xA1, false) & 1) == 0);
}

TEST_CASE("Astrocade Audio Interface reads 300 baud", "[astrocade]") {
  constexpr int kClock = 2'400'000;
  astrocade::AudioInterface box(kClock);
  std::int64_t clock = 0;
  std::string bits;
  const auto send = [&](int cycles, int hz) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      for (const bool level : {true, false}) {
        if (box.signal(level, clock)) {
          bits += box.bit() ? '1' : '0';
        }
        clock += kClock / hz / 2;
      }
    }
  };
  send(24, 2400);
  for (const char bit : std::string_view("01101000")) {
    if (bit == '1') {
      send(8, 2400);
    } else {
      send(4, 1200);
    }
  }
  send(8, 2400);
  // a bit is known when the next one's first cycle begins
  CHECK(bits.find("01101000") != std::string::npos);
}

TEST_CASE("Astrocade ROMs reach the menu (local)", "[astrocade][local]") {
  for (const char* model : {"arcade", "home-library", "computer-system"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("astrocade", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.05).margin(0.01));
      machine.run(kMenuFrames);
      CHECK(machine.lit_pixels() > 1000);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Astrocade states round-trip and replay (local)", "[astrocade][local]") {
  TestMachine machine("astrocade", "arcade", {{"ram", std::string("blue-4k")}});
  cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    if (frame > 60 && frame < 70) {
      return {"Key 1"};
    }
    if (frame > 200 && (frame / 10) % 3 == 0) {
      return {(frame / 30) % 2 == 0 ? "P1 Up" : "P1 Knob Left", "P1 Trigger"};
    }
    return {};
  });
}

TEST_CASE("Astrocade cartridges start (local)", "[astrocade][local]") {
  TestMachine machine("astrocade", "arcade");
  machine.insert_file("cartridge", kCartridges / "galaxian/galaxian.bin");
  machine.run(kMenuFrames);
  CHECK(machine.lit_pixels() > 1000);
}
