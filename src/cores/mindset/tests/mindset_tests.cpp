// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mindset: the graphics coprocessor's copies, the BIOS's start, a game from its disk, and states that replay.

#include "cores/mindset/coprocessor.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::mindset::Coprocessor;
using cores::testing::TestMachine;

const std::filesystem::path kVyper = cores::testing::kLocalData / "mindset/vyper/vyper.imd";

// A coprocessor with its memory, whose words are the other way round than the CPU's.
struct Bench {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x40000);
  std::vector<std::uint8_t> video = std::vector<std::uint8_t>(0x8000);
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x8000);
  Coprocessor chip{ram, video, rom};

  static constexpr std::size_t kPacket = 0x1000;
  static constexpr std::size_t kSource = 0x2000;
  static constexpr std::size_t kDestination = 0x3000;

  static void put(std::vector<std::uint8_t>& memory, std::size_t address, int value) {
    memory[address] = static_cast<std::uint8_t>(value >> 8);
    memory[address + 1] = static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] int word(std::size_t address) const { return ram[address] << 8 | ram[address + 1]; }

  int run(int mode, int source_shift, int shift, int width, int height) {
    put(video, 0x7D76, 0x0101);
    put(video, 0x7D78, kPacket);
    put(video, 0x7D7A, 0);
    std::size_t at = kPacket;
    for (const int value : {mode, static_cast<int>(kSource), source_shift, static_cast<int>(kDestination), shift, width,
                            height, 4, 4, 0xFFFF, 0, 0, 0xFFFF, 0}) {
      put(ram, at, value);
      at += 2;
    }
    return chip.start();
  }
};

} // namespace

TEST_CASE("Mindset coprocessor copies whole words", "[mindset]") {
  Bench bench;
  Bench::put(bench.ram, Bench::kSource, 0x1234);
  Bench::put(bench.ram, Bench::kSource + 4, 0x5678);
  CHECK(bench.run(0x4100, 15, 15, 16, 2) > 4);
  CHECK(bench.word(Bench::kDestination) == 0x1234);
  CHECK(bench.word(Bench::kDestination + 4) == 0x5678);
  CHECK(bench.word(Bench::kDestination + 2) == 0);
}

TEST_CASE("Mindset coprocessor shifts and masks a row", "[mindset]") {
  Bench bench;
  Bench::put(bench.ram, Bench::kSource, 0xABCD);
  Bench::put(bench.ram, Bench::kDestination, 0x1111);
  Bench::put(bench.ram, Bench::kDestination + 2, 0x2222);
  // Sixteen bits from the source's first one to the destination's ninth.
  bench.run(0x0100, 15, 7, 16, 1);
  CHECK(bench.word(Bench::kDestination) == 0x11AB);
  CHECK(bench.word(Bench::kDestination + 2) == 0xCD22);
}

TEST_CASE("Mindset coprocessor leaves pixels of 0 out", "[mindset]") {
  Bench bench;
  Bench::put(bench.ram, Bench::kSource, 0x0A0B);
  Bench::put(bench.ram, Bench::kDestination, 0x1234);
  bench.run(0x0100 | 0x1000 | 0x0040, 15, 15, 16, 1); // pixels of four bits
  CHECK(bench.word(Bench::kDestination) == 0x1A3B);
}

TEST_CASE("Mindset coprocessor combines the source with what is there", "[mindset]") {
  const std::array<int, 8> expected = {0x0FF0, 0x0330, 0x3FF3, 0x3CC3, 0xF00F, 0x3003, 0xF33F, 0xC33C};
  for (std::size_t how = 0; how < expected.size(); ++how) {
    Bench bench;
    Bench::put(bench.ram, Bench::kSource, 0x0FF0);
    Bench::put(bench.ram, Bench::kDestination, 0x3333);
    bench.run(0x0100 | static_cast<int>(how) << 2, 15, 15, 16, 1);
    INFO("operation " << how);
    CHECK(bench.word(Bench::kDestination) == expected[how]);
  }
}

TEST_CASE("Mindset starts (local)", "[mindset][local]") {
  for (const bool stereo : {true, false}) {
    DYNAMIC_SECTION((stereo ? "with" : "without") << " the stereo module") {
      TestMachine machine("mindset", "mindset", {{"stereo_module", stereo}});
      machine.run(900);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("Mindset runs Vyper from its disk (local)", "[mindset][local]") {
  TestMachine machine("mindset", "mindset");
  machine.insert_file("drive_a", kVyper);
  machine.run(350);
  machine.press_shifted("Key Alt", "Key Reset"); // out of the settings, which come first when the battery was out
  auto* drives = machine.session().core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  machine.run(1500);
  CHECK(drives->drives().front().steps > 5);
  CHECK(machine.lit_pixels() > 2000);
}

TEST_CASE("Mindset states replay (local)", "[mindset][local]") {
  TestMachine machine("mindset", "mindset");
  machine.insert_file("drive_a", kVyper);
  machine.run(400);
  cores::testing::check_replay(machine, 600, [](int frame) {
    return frame % 20 < 4 ? std::vector<std::string>{"Key Space", "P1 Fire"} : std::vector<std::string>{};
  });
}

TEST_CASE("Mindset controls are bound (local)", "[mindset][local]") {
  TestMachine machine("mindset", "mindset");
  cores::testing::check_controls(machine);
}
