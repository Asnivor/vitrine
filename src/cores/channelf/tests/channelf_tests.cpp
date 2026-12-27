// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/channelf/cartridge.h"
#include "cores/channelf/tone.h"
#include "cores/channelf/video.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::channelf::Cartridge;
using cores::channelf::Timing;
using cores::channelf::Tone;
using cores::channelf::Video;
using cores::testing::TestMachine;

constexpr Timing kAmerican = {1'789'773, 112, 4, 0, 264};
constexpr std::uint8_t kGreenDot = 0x00;
const std::filesystem::path kCartridges = cores::testing::kLocalData / "channelf/unpacked";

std::size_t place(int column, int row) {
  return static_cast<std::size_t>(row) * Video::kColumns + static_cast<std::size_t>(column);
}

} // namespace

TEST_CASE("Channel F: a dot is written at the next sync pulse, from what the ports hold then", "[channelf]") {
  Video video(kAmerican);
  std::ranges::fill(video.memory(), std::uint8_t{0});
  video.set_colour(kGreenDot);
  video.set_column(static_cast<std::uint8_t>(~20));
  video.set_row(static_cast<std::uint8_t>(~10));
  video.run_to(10);
  video.set_write(true);
  video.run_to(500); // nothing while the line is up
  CHECK(video.memory()[place(20, 10)] == 0);
  video.run_to(4 * 112 + 60);
  video.set_write(false);
  video.run_to(4 * 112 + 97);
  CHECK(video.memory()[place(20, 10)] == 0);
  video.set_column(static_cast<std::uint8_t>(~21)); // too early: the dot goes here
  video.run_to(5 * 112);
  CHECK(video.memory()[place(20, 10)] == 0);
  CHECK(video.memory()[place(21, 10)] == 3);

  SECTION("within the pulse, at once") {
    video.set_write(true);
    video.set_column(static_cast<std::uint8_t>(~30));
    video.run_to(5 * 112 + 100);
    video.set_write(false);
    CHECK(video.memory()[place(30, 10)] == 3);
  }
}

TEST_CASE("Channel F: a row's background comes from dots 125 and 126, one line late", "[channelf]") {
  Video video(kAmerican);
  std::ranges::fill(video.memory(), std::uint8_t{0});
  video.memory()[place(125, 20)] = 2;
  video.memory()[place(126, 20)] = 1; // its low bit counts for nothing
  video.memory()[place(6, 20)] = 1;
  video.run_to(264 * 112);
  const auto pixel = [&](int x, int y) { return video.pixels()[static_cast<std::size_t>(y * Video::kWidth + x)]; };
  constexpr int kTop = (20 - Video::kFirstRow) * 4;
  CHECK(pixel(0, kTop) == 0xFFFDFDFD);     // still on black, where a dot is white
  CHECK(pixel(0, kTop + 1) == 0xFF4B3FF3); // blue
  CHECK(pixel(1, kTop + 1) == 0xFFCED0FF); // on light blue
  CHECK(pixel(1, kTop + 4) == 0xFFCED0FF);
  CHECK(pixel(1, kTop + 5) == 0xFF101010);
}

TEST_CASE("Channel F: the first consoles' notes die away, the later ones' don't", "[channelf]") {
  for (const bool dies_away : {true, false}) {
    Tone tone(dies_away);
    tone.power_on();
    tone.set_counter(2, 0);
    CHECK(tone.level() == 0);
    tone.set_choice(0x40, 0);
    CHECK(tone.level() == Tone::kFull);
    for (int line = 1; line <= 160; ++line) { // 10 ms
      tone.set_counter(2, line * 112);
    }
    CHECK((tone.level() < Tone::kFull / 2) == dies_away);
    CHECK(tone.level() > 0);
    for (int line = 161; line <= 800; ++line) {
      tone.set_counter(2, line * 112);
    }
    CHECK((tone.level() == 0) == dies_away);
    tone.set_choice(0, 90'000);
    CHECK(tone.level() == 0);
    tone.set_choice(0x40, 90'300); // off for a moment, and it is loud again
    CHECK(tone.level() == Tone::kFull);
    tone.set_choice(0xC0, 90'300);
    tone.set_counter(0x08, 90'300);
    CHECK(tone.level() == 0);
    tone.set_counter(0x28, 90'300);
    CHECK(tone.level() > 0);
  }
}

TEST_CASE("Channel F: cartridges", "[channelf]") {
  Cartridge cartridge;
  CHECK(cartridge.read(0x0800) == 0xFF);

  SECTION("with memory") {
    std::vector<std::uint8_t> image(0x1800, 0x12);
    cartridge.insert(image);
    CHECK(cartridge.has_timer());
    CHECK(cartridge.read(0x0800) == 0x12);
    CHECK(cartridge.read(0x1FFF) == 0x12);
    CHECK(cartridge.read(0x2000) == 0xFF);
    cartridge.write(0x2801, 0x77);
    cartridge.write(0x0900, 0x77);
    CHECK(cartridge.read(0x2801) == 0x77);
    CHECK(cartridge.read(0x0900) == 0x12);
    cartridge.write(0x8000, 0);
    CHECK(cartridge.light_on());
    cartridge.write(0x3800, 0);
    CHECK_FALSE(cartridge.light_on());
  }
  SECTION("in banks") {
    std::vector<std::uint8_t> image(0x40000);
    for (std::size_t at = 0; at < image.size(); ++at) {
      image[at] = static_cast<std::uint8_t>(at / 0x1000);
    }
    cartridge.insert(image);
    CHECK(cartridge.read(0x0800) == 0);
    cartridge.write(0x3000, 0x05);
    CHECK(cartridge.read(0x0800) == 10);
    CHECK(cartridge.read(0x1800) == 11);
    cartridge.write(0x3000, 0x25);
    CHECK(cartridge.read(0x0800) == 11);
  }
  SECTION("not one") {
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>{}));
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(0x80000)));
    CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(0x10001)));
    CHECK_NOTHROW(Cartridge::check(std::vector<std::uint8_t>(0x800)));
  }
}

TEST_CASE("Channel F: its own games come up (local)", "[channelf]") {
  for (const char* model : {"channelf", "channelf2", "videoplay", "videoplay2", "luxor", "luxor2", "grandstand"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("channelf", model);
      machine.run(180); // clears the picture, then "F?"
      const auto asks = machine.picture();
      machine.press({"TIME"}); // game 1, Hockey
      machine.run(20);
      machine.press({"START"});
      machine.run(150);
      CHECK(machine.rows_changed(asks) > 40);
    }
  }
}

TEST_CASE("Channel F: the bits of Videocarts 10 and 18 (local)", "[channelf]") {
  const std::vector<std::pair<const char*, int>> boards = {{"maze.bin", 0x24}, {"hangman.bin", 0x20}};
  for (const auto& [file, port] : boards) {
    TestMachine machine("channelf", "channelf"); // skips where the local data isn't
    machine.insert_file("cartridge", kCartridges / file);
    Cartridge cartridge;
    cartridge.insert(cores::testing::read_file(kCartridges / file));
    INFO(file);
    REQUIRE(cartridge.has_port(static_cast<std::uint8_t>(port)));
    const auto low = static_cast<std::uint8_t>(port);
    const auto high = static_cast<std::uint8_t>(port + 1);
    cartridge.output(high, 0x5A);
    cartridge.output(low, 0x09); // write a 1
    cartridge.output(low, 0x02); // another address
    CHECK((cartridge.input(low) & 0x80) == 0);
    cartridge.output(low, 0x00);
    CHECK((cartridge.input(low) & 0x80) != 0);
    cartridge.output(high, 0x5B);
    CHECK((cartridge.input(low) & 0x80) == 0);
  }
}

TEST_CASE("Channel F: cartridges run (local)", "[channelf]") {
  for (const char* file : {"tctactoe.bin", "dsrtfox.bin", "spitfire.bin", "spacewar.bin", "maze.bin", "hangman.bin",
                           "dodgeit.bin", "alieninv.bin", "schach.bin", "vwhzball.bin", "multigame.bin"}) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("channelf", "channelf");
      machine.run(180);
      const auto built_in = machine.picture();
      machine.insert_file("cartridge", kCartridges / file);
      machine.run(240); // most ask "G?" as the console does
      machine.press({"TIME"}, 8, 60);
      machine.press({"START"}, 8, 120);
      CHECK(machine.lit_pixels() > 200);
      CHECK(machine.rows_changed(built_in) > 4);
    }
  }
}

TEST_CASE("Channel F: a game replays (local)", "[channelf][determinism]") {
  TestMachine machine("channelf", "channelf");
  machine.insert_file("cartridge", kCartridges / "dodgeit.bin");
  machine.run(200);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame % 100 < 10) {
      return {"TIME"};
    }
    if (frame % 100 < 60 && frame % 100 > 50) {
      return {"START"};
    }
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{"P1 Right", "P2 Forward"};
  });
}
