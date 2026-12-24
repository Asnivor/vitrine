// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The COSMAC VIP: its operating system, CHIP-8 and CHIP-8X programs, the colour and sound boards, Tiny BASIC, tapes in
// real time and accelerated, and states.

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

// The operating system answers when C is down as the reset ends.
void start_monitor(TestMachine& machine) {
  machine.press({"Pad C", "Reset"}, 5, 0);
  machine.press({"Pad C"}, 10, 10);
}
void key_in(TestMachine& machine, std::string_view digits) {
  for (const char digit : digits) {
    machine.press({std::string("Pad ") + digit}, 6, 8);
  }
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

// The loudest sample of the next frames, on one side.
int loudest(TestMachine& machine, int frames, std::size_t side = 0) {
  int peak = 0;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    const auto samples = machine.session().core().audio().samples;
    for (std::size_t index = side; index < samples.size(); index += 2) {
      peak = std::max(peak, std::abs(static_cast<int>(samples[index])));
    }
  }
  return peak;
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("COSMAC VIP picture and sound lengths (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.0).epsilon(0.001));
  const auto video = machine.session().core().video();
  CHECK(video.width == 96);
  CHECK(video.height == 242);
  std::size_t samples = 0;
  constexpr int kFrames = 600;
  for (int frame = 0; frame < kFrames; ++frame) {
    machine.run(1);
    samples += machine.session().core().audio().samples.size() / 2;
  }
  CHECK(static_cast<double>(samples) == Catch::Approx(kFrames * emu::kAudioSampleRate / 60.0).epsilon(0.001));
  cores::testing::check_controls(machine);
}

TEST_CASE("COSMAC VIP without a program starts in its operating system (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711");
  machine.run(60);
  CHECK(machine.lit_pixels() > 20);
  key_in(machine, "02340A5");
  CHECK(machine.peek(0x234) == 0xA5);
}

TEST_CASE("COSMAC VIP operating system changes memory (local)", "[vip][local]") {
  for (const char* model : {"vp-711", "vp-111"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("vip", model);
      start_monitor(machine);
      key_in(machine, "02340"); // address 0234, and 0 to write from there
      key_in(machine, "A55A");
      CHECK(machine.peek(0x234) == 0xA5);
      CHECK(machine.peek(0x235) == 0x5A);
      CHECK(machine.lit_pixels() > 50); // the address and the byte, in the middle of the picture
    }
  }
}

TEST_CASE("COSMAC VIP runs machine code at address 0 (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711");
  // LDI 03; PHI R3; LDI 00; PLO R3; LDI 5A; STR R3; BR here
  machine.insert("program", {0xF8, 0x03, 0xB3, 0xF8, 0x00, 0xA3, 0xF8, 0x5A, 0x53, 0x30, 0x09}, "poke.ram");
  machine.run(5);
  CHECK(machine.peek(0x300) == 0x5A);
  // it is still there after a power cycle
  machine.press({"Power"}, 2, 10);
  CHECK(machine.peek(0x300) == 0x5A);
}

TEST_CASE("COSMAC VIP runs CHIP-8 programs (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711");
  // VA = 7 + 5; store V0 to VA at 0300; wait for key 7 and store that
  machine.insert("program",
                 {0x6A, 0x07, 0x7A, 0x05, 0xA3, 0x00, 0xFA, 0x55, 0xF0, 0x0A, 0xA3, 0x20, 0xF0, 0x55, 0x12, 0x0E},
                 "sum.ch8");
  machine.run(60);
  CHECK(machine.peek(0x30A) == 12);
  CHECK(machine.peek(0x320) == 0);
  machine.press({"Pad 7"}, 8, 8);
  CHECK(machine.peek(0x320) == 7);
}

TEST_CASE("COSMAC VIP refuses programs it can't hold (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-111", {{"ram", std::string("1")}});
  machine.session().run_frame(machine.session().make_input());
  CHECK_THROWS(machine.insert("program", std::vector<std::uint8_t>(1024, 0x12), "long.ch8")); // the 1K board
  CHECK_NOTHROW(machine.insert("program", std::vector<std::uint8_t>(400, 0x12), "short.ch8"));
}

TEST_CASE("COSMAC VIP plays Space Invaders (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711");
  machine.insert_file("program", kSoftware / "Chip-8/Chip-8 Games/Space Invaders [David Winter].ch8");
  machine.run(300);
  CHECK(machine.lit_pixels() > 300);
  CHECK(colours_of(machine).size() == 2);
}

TEST_CASE("COSMAC VIP keypads have a flag line each (local)", "[vip][local]") {
  // OUT 2 with 5; B3: write 1 to 0200; B4: write 1 to 0201; again
  const std::vector<std::uint8_t> program = {0xF8, 0x02, 0xB3, 0xF8, 0x00, 0xA3, 0xE4, 0xF8, 0x00, 0xB4, 0xF8,
                                             0x20, 0xA4, 0x62, 0x24, 0x3E, 0x14, 0xF8, 0x01, 0x53, 0x3F, 0x0D,
                                             0x13, 0xF8, 0x01, 0x53, 0x23, 0x30, 0x0D, 0x00, 0x00, 0x00, 0x05};
  TestMachine machine("vip", "vp-711");
  machine.insert("program", program, "pads.ram");
  machine.run(5);
  machine.press({"Pad 4"}, 3, 3);
  CHECK(machine.peek(0x200) == 0);
  machine.press({"P2 Pad 5"}, 3, 3);
  CHECK(machine.peek(0x200) == 0);
  CHECK(machine.peek(0x201) == 1);
  machine.press({"Pad 5"}, 3, 3);
  CHECK(machine.peek(0x200) == 1);
}

TEST_CASE("COSMAC VIP colour board (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711", {{"colour", true}, {"sound", std::string("vp-595")}});
  machine.insert_file("program", kSoftware / "Chip-8/Chip-8X/bombs_away_color.c8x");
  machine.run(300);
  CHECK(colours_of(machine).size() >= 4); // two dot colours, the background and the edge
}

TEST_CASE("COSMAC VIP sounds (local)", "[vip][local]") {
  // SEQ; BR here
  const std::vector<std::uint8_t> tone = {0x7B, 0x30, 0x01};
  for (const char* board : {"speaker", "vp-595"}) {
    DYNAMIC_SECTION(board) {
      TestMachine machine("vip", "vp-711", {{"sound", std::string(board)}});
      machine.insert("program", tone, "tone.ram");
      machine.run(3);
      CHECK(loudest(machine, 5) > 1000);
    }
  }
  SECTION("PIN-8 plays its two voices on the VP-550") {
    TestMachine machine("vip", "vp-711", {{"sound", std::string("vp-550")}});
    machine.insert_file("program", kSoftware / "Vip/yankee.ram");
    machine.run(60);
    CHECK(loudest(machine, 300) > 1000);
  }
}

TEST_CASE("COSMAC VIP Tiny BASIC (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711", {{"basic", true}, {"colour", true}, {"sound", std::string("vp-595")}});
  machine.run(200);
  const int prompt = machine.lit_pixels();
  CHECK(prompt > 5);
  machine.type("PRINT 6", 5, 6);
  machine.run(20);
  CHECK(machine.lit_pixels() > prompt + 30);
  cores::testing::check_controls(machine);
}

TEST_CASE("COSMAC VIP tapes save and load, accelerated or not (local)", "[vip][local]") {
  constexpr std::size_t kPage = 256;
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("vip", "vp-711", {{"accelerate", accelerate}});
    std::vector<std::uint8_t> page(kPage * 2 + 1);
    for (std::size_t index = 0; index < page.size(); ++index) {
      page[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
    }
    machine.insert("program", page, "page.ram");
    start_monitor(machine);
    machine.press({"Record Tape"}, 1, 0);
    key_in(machine, "0000F2"); // address 0000, F to write tape, 2 pages
    machine.run(900);
    machine.press({"Stop Tape"}, 1, 1);
    machine.press({"Rewind Tape"}, 1, 1);
    start_monitor(machine);
    key_in(machine, "0400B"); // to 0400
    machine.press({"Play Tape"}, 1, 0);
    key_in(machine, "2");
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    const int index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    loaded[index] = machine.memory(0x400, kPage * 2);
    CHECK(loaded[index] == std::vector<std::uint8_t>(page.begin(), page.begin() + kPage * 2));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("COSMAC VIP runs RCA's Floating Point BASIC (local)", "[vip][local]") {
  TestMachine machine("vip", "vp-711", {{"ram", std::string("32")}, {"keyboard", std::string("ascii")}});
  machine.insert_file("program", kSoftware / "Vip/fpb_color_skip_loader.bin");
  machine.run(300);
  CHECK(machine.lit_pixels() > 50);
}

TEST_CASE("COSMAC VIP states round-trip and replay (local)", "[vip][local]") {
  const auto play = [](int frame) -> std::vector<std::string> {
    const bool down = frame > 60 && (frame / 6) % 3 == 0;
    return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Pad 5" : "Pad 4"} : std::vector<std::string>{};
  };
  SECTION("CHIP-8") {
    TestMachine machine("vip", "vp-711");
    machine.insert_file("program", kSoftware / "Chip-8/Chip-8 Games/Space Invaders [David Winter].ch8");
    cores::testing::check_replay(machine, 501, play);
  }
  SECTION("all boards") {
    TestMachine machine("vip", "vp-711", {{"colour", true}, {"sound", std::string("vp-550")}, {"basic", true}});
    cores::testing::check_replay(machine, 301, play);
  }
  SECTION("the music interrupt") {
    TestMachine machine("vip", "vp-711", {{"sound", std::string("vp-550")}});
    machine.insert_file("program", kSoftware / "Vip/yankee.ram");
    cores::testing::check_replay(machine, 301, play);
  }
}
