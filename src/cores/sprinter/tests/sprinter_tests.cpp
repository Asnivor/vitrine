// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sprinter: the loader sends the logic its configuration and the BIOS starts, Estex DSS runs from floppy and hard
// disk, the accelerator does what its opcodes say, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/sprinter/accelerator.h"
#include "cores/sprinter/video.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::sprinter::Accelerator;
using cores::sprinter::Video;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "sprinter";

std::vector<std::uint8_t> software_or_skip(const std::filesystem::path& name) {
  const auto file = kSoftware / name;
  if (!std::filesystem::exists(file)) {
    SKIP("Not here: " << file.string());
  }
  return cores::testing::read_file(file);
}

// The four bytes of the square at a column and a row of the first screen.
void set_square(Video& video, int column, int row, std::uint8_t kind, std::uint8_t place, std::uint8_t part) {
  const auto at = static_cast<std::uint32_t>((1 + column * 2) * 1024 + 0x300 + row * 4);
  video.write(at, kind);
  video.write(at + 1, place);
  video.write(at + 2, part);
}

std::uint32_t pixel(const Video& video, int x, int y) {
  const auto view = video.view();
  return view.pixels[static_cast<std::ptrdiff_t>(y) * view.pitch + x];
}

} // namespace

TEST_CASE("Sprinter squares show dots, and make the interrupt where a row of them ends", "[sprinter]") {
  Video video;
  constexpr std::uint8_t kDots256 = 0x20;
  constexpr std::uint8_t kInterrupt = 0xFD;
  set_square(video, 0, 0, kDots256, 0x08, 0x00); // from line 8, dot 0
  video.write(8 * 1024, 7);
  video.write(7 * 1024 + 0x3E0, 0x12); // colour 7 of the first palette
  video.write(7 * 1024 + 0x3E1, 0x34);
  video.write(7 * 1024 + 0x3E2, 0x56);
  set_square(video, 2, 1, kInterrupt, 0, 0);
  set_square(video, 3, 1, kInterrupt, 0, 0);
  video.begin_frame(0, true);
  video.end_frame();

  // The picture's place at power-on is right where the borders of the visible part leave it.
  CHECK(pixel(video, Video::kBorderLeft, Video::kBorderTop) == 0xFF123456U);
  CHECK(pixel(video, Video::kBorderLeft + 1, Video::kBorderTop) == 0xFF123456U);
  CHECK(pixel(video, Video::kBorderLeft + 2, Video::kBorderTop) == 0xFF000000U);

  // Row 1 is the beam's fourth, and column 4, the first after the two, its eleventh: on the row's last line.
  const int at = ((3 * 8 + 7) * Video::kLineDots + 10 * 16) * Video::kDotClocks;
  CHECK(video.next_interrupt(-1) == at);
  CHECK(video.next_interrupt(at) == Video::kNoInterrupt);
}

TEST_CASE("Sprinter accelerator opcodes", "[sprinter]") {
  Accelerator accelerator;
  accelerator.fetched(0x6D, false);
  CHECK(accelerator.what() == 0); // not while it is off
  accelerator.fetched(0xDD, true);
  accelerator.fetched(0x6D, true);
  CHECK(accelerator.what() == 0); // nor after a prefix
  accelerator.fetched(0x6D, true); // LD L,L
  CHECK((accelerator.what() & Accelerator::kBlock) != 0);
  accelerator.store(3, 0x0F);
  accelerator.fetched(0xAE, true); // XOR (HL)
  accelerator.store(3, 0xFF);
  CHECK(accelerator.load(3) == 0xF0);
  accelerator.fetched(0x40, true); // LD B,B
  CHECK(accelerator.what() == 0);
}

TEST_CASE("Sprinter BIOS versions start (local)", "[sprinter][local]") {
  for (const char* bios : {"2.13", "2.17", "3.00", "3.03", "3.04", "3.05", "3.06"}) {
    DYNAMIC_SECTION(bios) {
      TestMachine machine("sprinter", "sp2000", {{"bios", std::string(bios)}});
      machine.run(400);
      CHECK(machine.lit_pixels() > 100);
      cores::testing::check_controls(machine);
    }
  }
}

// The loader of DSS leaves the BIOS's black screen for its menu, or its file manager, on blue.
TEST_CASE("Sprinter starts Estex DSS from a floppy and from a hard disk (local)", "[sprinter][local]") {
  constexpr std::size_t kMenu = 30'000; // dots lit: the BIOS's own text has fewer than 10,000
  SECTION("the first floppy drive") {
    TestMachine machine("sprinter", "sp2000");
    machine.insert("disk1", software_or_skip("floppy/dss_1_60.img"), "dss_1_60.img");
    machine.run(2300);
    CHECK(machine.lit_pixels() > kMenu);
  }
  SECTION("the same with BIOS 2.13, which sums its settings another way") {
    TestMachine machine("sprinter", "sp2000", {{"bios", std::string("2.13")}});
    machine.insert("disk1", software_or_skip("floppy/dss_1_60.img"), "dss_1_60.img");
    machine.run(2300);
    CHECK(machine.lit_pixels() > kMenu);
  }
  SECTION("a hard disk") {
    TestMachine machine("sprinter", "sp2000", {{"bios", std::string("3.06")}});
    machine.insert("hdd1", software_or_skip("hdd/dss.vhd"), "dss.vhd");
    machine.run(3000);
    CHECK(machine.lit_pixels() > kMenu);
  }
}

TEST_CASE("Sprinter picture timing (local)", "[sprinter][local]") {
  TestMachine machine("sprinter", "sp2000");
  // 320 lines of 896 dots at 14 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(14e6 / (896 * 320)));
  machine.run(50);
  const auto audio = machine.session().core().audio();
  CHECK(audio.samples.size() / 2 == Catch::Approx(emu::kAudioSampleRate * 896.0 * 320 / 14e6).margin(2));
}

TEST_CASE("Sprinter states replay (local)", "[sprinter][local]") {
  TestMachine machine("sprinter", "sp2000");
  machine.insert("disk1", software_or_skip("floppy/dss_1_60.img"), "dss_1_60.img");
  machine.run(60);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    return frame % 50 < 5 ? std::vector<std::string>{"Key Down", "P1 Up"} : std::vector<std::string>{};
  });
}
