// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Pasopias: BASIC answers the keyboard, tapes load, PACs keep what is written, and states replay.

#include "cores/pasopia/pac.h"
#include "cores/pasopia/video7.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr const char* kModels[] = {"pasopia7", "pasopia"};
constexpr int kBootFrames = 300;

// To BASIC's prompt, past its questions: how many files, and on the Pasopia 7 how many disk drives before that.
void start_basic(TestMachine& machine) {
  machine.run(kBootFrames);
  machine.type("\n");
  machine.run(100);
  machine.type("\n");
  machine.run(100);
}

TEST_CASE("Pasopia BASIC answers the keyboard (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model);
      start_basic(machine);
      CHECK(machine.lit_pixels() > 500);
      machine.type("POKE 45000,42\n");
      machine.run(20);
      CHECK(machine.peek(45000, "RAM") == 42);
    }
  }
}

TEST_CASE("Pasopia frames last as long as their sound (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.92).margin(0.01));
      std::size_t samples = 0;
      for (int frame = 0; frame < 600; ++frame) {
        machine.run(1);
        samples += machine.session().core().audio().samples.size() / 2;
      }
      CHECK(static_cast<double>(samples) / 48000.0 == Catch::Approx(600 / 59.92).margin(0.01));
    }
  }
}

TEST_CASE("Pasopia states round-trip and replay (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model, {{"pac1", std::string("ram32")}, {"disk_unit", true}});
      start_basic(machine);
      cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
        const bool down = (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("Pasopia PACs hold an address and give its byte", "[pasopia]") {
  cores::pasopia::PacSlot slot({"pac1", "PAC", {"bin"}, true});
  CHECK(slot.read() == 0xFF);
  slot.fit_ram(0x8000);
  slot.write(0, 0x34);
  slot.write(1, 0x12);
  slot.write(2, 0x56);
  slot.write(0, 0x35);
  CHECK(slot.read() == 0x00);
  slot.write(0, 0x34);
  CHECK(slot.read() == 0x56);
  CHECK_THROWS(slot.add(std::vector<std::uint8_t>(0x5000), "odd.bin"));
  slot.add(std::vector<std::uint8_t>(0x4000, 0x77), "pac.bin");
  CHECK(slot.read() == 0x77);
  CHECK_FALSE(slot.written(0).has_value());
  slot.write(2, 0x78);
  REQUIRE(slot.written(0).has_value());
}

TEST_CASE("Pasopia 7 planes take the CPU's data together", "[pasopia]") {
  cores::pasopia::Display display;
  cores::pasopia::Video7 video(display);
  video.power_on();
  video.write_control(0);
  video.write_planes(0x73); // all three selected, data to blue and red only
  video.write(5, 0x5A);
  CHECK(video.planes()[5] == 0x5A);
  CHECK(video.planes()[0x4005] == 0x5A);
  CHECK(video.planes()[0x8005] == 0xFF);
  video.write_planes(0x11);
  CHECK(video.read(5) == 0x5A);
}

} // namespace
