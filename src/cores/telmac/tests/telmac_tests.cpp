// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Telmac 1800 and 2000 and the Oscom Nano: their monitors, CHIP-8 programs, colour, the tone, tapes and states.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "cdp1802/emma02/data";
constexpr const char* kModels[] = {"telmac1800", "telmac2000", "nano"};

std::string key(std::string_view model, char digit) { return std::string(model == "nano" ? "Pad " : "Key ") + digit; }
void start_monitor(TestMachine& machine, std::string_view model) {
  if (model == "nano") {
    machine.press({"Monitor"}, 5, 20);
    return;
  }
  machine.press({"Key C", "Reset"}, 5, 0);
  machine.press({"Key C"}, 10, 10);
}
void key_in(TestMachine& machine, std::string_view model, std::string_view digits) {
  for (const char digit : digits) {
    machine.press({key(model, digit)}, 6, 8);
  }
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("Telmac pictures and frame rates (local)", "[telmac][local]") {
  TestMachine first("telmac", "telmac1800");
  CHECK(first.session().core().refresh_rate().to_double() == Catch::Approx(59.64).epsilon(0.001));
  CHECK(first.session().core().video().height == 242);
  TestMachine second("telmac", "telmac2000");
  CHECK(second.session().core().refresh_rate().to_double() == Catch::Approx(50.08).epsilon(0.001));
  CHECK(second.session().core().video().height == 288);
}

TEST_CASE("Telmacs without a program start in their monitors (local)", "[telmac][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("telmac", model);
      machine.run(60);
      CHECK(machine.lit_pixels() > 20);
      key_in(machine, model, "0234089EF"); // digits of the Nano pad's second half
      CHECK(machine.peek(0x234) == 0x89);
      CHECK(machine.peek(0x235) == 0xEF);
    }
  }
}

TEST_CASE("Telmac monitors change memory (local)", "[telmac][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("telmac", model);
      start_monitor(machine, model);
      key_in(machine, model, "02340A55A"); // address 0234, 0 to write, then the bytes
      CHECK(machine.peek(0x234) == 0xA5);
      CHECK(machine.peek(0x235) == 0x5A);
      CHECK(machine.lit_pixels() > 50);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Telmacs run CHIP-8 programs (local)", "[telmac][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("telmac", model);
      machine.insert_file("program", kSoftware / "Chip-8/Chip-8 Games/Space Invaders [David Winter].ch8");
      machine.run(300);
      CHECK(machine.lit_pixels() > 300);
    }
  }
}

TEST_CASE("Telmac 2000 colour memory and backgrounds (local)", "[telmac][local]") {
  TestMachine machine("telmac", "telmac2000");
  std::vector<std::uint8_t> program = {
      0x71, 0x00,                                     // no interrupts
      0xE0, 0x64, 0x01,                               // OUT 4 with 1: the colour memory at 8000
      0xF8, 0x80, 0xB3, 0xF8, 0x00, 0xA3,             // R3 = 8000
      0xF8, 0x06, 0x53, 0x13, 0x83, 0x3A, 0x0B,       // 06, a clear bit 0, which is green, through the page
      0x61, 0x00,                                     // OUT 1: the next background
      0xF8, 0x80, 0xB2, 0xE2, 0x69,                   // INP 1: the display on
      0xF8, 0x1F, 0xA4, 0xF8, 0x00, 0xB4, 0xD4, 0x30, // R4 goes round here, and R0 is the DMA's
      0x1F,
  };
  REQUIRE(program[0x1F] == 0xD4);
  program.resize(4096, 0xFF); // every dot lit
  machine.insert("program", program, "colour.ram");
  machine.run(10);
  const auto colours = colours_of(machine);
  CHECK(colours.contains(0xFF00FF00u));
}

TEST_CASE("Telmac tapes save and load, accelerated or not (local)", "[telmac][local]") {
  constexpr std::size_t kPage = 256;
  for (const char* model : {"telmac2000", "nano"}) {
    DYNAMIC_SECTION(model) {
      std::uint64_t frames[2] = {};
      for (const bool accelerate : {false, true}) {
        INFO((accelerate ? "accelerated" : "in real time"));
        TestMachine machine("telmac", model, {{"accelerate", accelerate}});
        std::vector<std::uint8_t> page(kPage);
        for (std::size_t index = 0; index < page.size(); ++index) {
          page[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
        }
        machine.insert("program", page, "page.ram");
        start_monitor(machine, model);
        machine.press({"Record Tape"}, 1, 0);
        key_in(machine, model, "0000F1");
        machine.run(700);
        machine.press({"Stop Tape"}, 1, 1);
        machine.press({"Rewind Tape"}, 1, 1);
        start_monitor(machine, model);
        key_in(machine, model, "0400B");
        machine.press({"Play Tape"}, 1, 0);
        key_in(machine, model, "1");
        const auto start = machine.session().core().counters().frame;
        REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
        frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
        CHECK(machine.memory(0x400, kPage) == page);
      }
      CHECK(frames[1] < frames[0]);
    }
  }
}

TEST_CASE("Telmac 2000 tone (local)", "[telmac][local]") {
  TestMachine machine("telmac", "telmac2000");
  // OUT 4 with 40; SEQ; BR here
  machine.insert("program", {0xE0, 0x64, 0x40, 0x7B, 0x30, 0x04}, "tone.ram");
  machine.run(3);
  int crossings = 0;
  int last = 0;
  constexpr int kFrames = 50;
  for (int frame = 0; frame < kFrames; ++frame) {
    machine.run(1);
    const auto samples = machine.session().core().audio().samples;
    for (std::size_t index = 0; index < samples.size(); index += 2) {
      const int sample = samples[index];
      if (std::abs(sample) > 500) {
        crossings += last != 0 && (sample > 0) != (last > 0) ? 1 : 0;
        last = sample;
      }
    }
  }
  // 1.75 MHz / 8 / 4 / 65 / 2, over a little less than a second
  CHECK(crossings / 2.0 == Catch::Approx(1'750'000 / 32.0 / 65 / 2 * kFrames / 50.08).epsilon(0.02));
}

TEST_CASE("Telmac states round-trip and replay (local)", "[telmac][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("telmac", model);
      machine.insert_file("program", kSoftware / "Chip-8/Chip-8 Games/Space Invaders [David Winter].ch8");
      cores::testing::check_replay(machine, 401, [&](int frame) -> std::vector<std::string> {
        const bool down = frame > 60 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{key(model, (frame / 18) % 2 == 0 ? '5' : '4')}
                    : std::vector<std::string>{};
      });
    }
  }
}
