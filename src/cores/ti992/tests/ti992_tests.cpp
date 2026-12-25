// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/ti992/picture.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using cores::ti992::Picture;

namespace {

bool shows(TestMachine& machine, std::string_view text) {
  constexpr std::uint64_t kText = 0xEC00;
  constexpr std::uint64_t kCells = 768;
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(memory != nullptr);
  std::string screen;
  for (std::uint64_t cell = 0; cell < kCells; ++cell) {
    screen += static_cast<char>(memory->peek(kText + cell));
  }
  return screen.find(text) != std::string::npos;
}

// As the shelf types: with the keyboard's own Shift for each character.
void enter(TestMachine& machine, const std::string& text) {
  host::Typist typist(machine.session().core(), "ti992");
  typist.type(text);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
}

void start_basic(TestMachine& machine) {
  REQUIRE(machine.run_until([&] { return shows(machine, "PRESS ANY KEY"); }, 100));
  enter(machine, " ~40{1}~60");
}

} // namespace

TEST_CASE("TI-99/2: a row holds the processor up to the character that ends it", "[ti992]") {
  constexpr std::uint8_t kRowEnd = 0x7F;
  std::array<std::uint8_t, 0x10000> memory{};
  memory[0xEC00] = 'A';
  memory[0xEC01] = 'B';
  memory[0xEC02] = kRowEnd;
  memory[0xEC03] = 'A'; // never seen
  memory[0x1C00 + 'A' * 8] = 0x80;
  memory[0xEF00] = 0x02; // black on white, in a white border
  const auto read = [&](std::uint16_t address) { return memory[address]; };
  Picture picture(kRowEnd);
  constexpr int kHeldForTwo = 2 * 8 / Picture::kDotsPerCycle + 1;
  CHECK(picture.draw(Picture::kTop, true, read) == kHeldForTwo);
  const std::uint32_t* line = picture.pixels() + Picture::kTop * Picture::kWidth;
  constexpr std::uint32_t kBlack = 0xFF000000;
  CHECK(std::count(line, line + Picture::kWidth, kBlack) == 1);
  CHECK(line[Picture::kLeft] == kBlack);
  CHECK(picture.draw(0, true, read) == 1);
  CHECK(picture.draw(Picture::kTop, false, read) == 0);
  CHECK(std::count(line, line + Picture::kWidth, kBlack) == 0);
}

TEST_CASE("TI-99/2: BASIC in both versions (local)", "[ti992][local]") {
  for (const char* model : {"32k", "24k"}) {
    INFO(model);
    TestMachine machine("ti992", model);
    cores::testing::check_controls(machine);
    start_basic(machine);
    enter(machine, "PRINT 6*7;\"A:B?\"\n");
    CHECK(machine.run_until([&] { return shows(machine, " 42 A:B?"); }, 120));
  }
}

TEST_CASE("TI-99/2: a program goes to the Hexbus disk drive and back (local)", "[ti992][hexbus][local]") {
  TestMachine machine("ti992", "32k");
  std::vector<std::uint8_t> disk(368640, 0xE5); // with a volume's first sector and an empty catalogue
  std::fill(disk.begin(), disk.begin() + 512, std::uint8_t{0});
  constexpr std::string_view kVolume = "EMPTY     ";
  std::ranges::copy(kVolume, disk.begin());
  const std::array<std::uint8_t, 10> shape{0x05, 0xA0, 18, 'D', 'S', 'K', ' ', 40, 2, 2};
  std::ranges::copy(shape, disk.begin() + 10);
  disk[0x38] = 3; // its first two sectors are taken
  machine.insert("disk1", disk, "empty.dsk");
  start_basic(machine);
  enter(machine, " 10 PRINT \"SAVED\"&\"WELL\"\n~40SAVE HEXBUS.101.TEST\n~900NEW\n~60OLD HEXBUS.101.TEST\n~500RUN\n");
  CHECK(machine.run_until([&] { return shows(machine, "SAVEDWELL"); }, 120));
  enter(machine, "~60OLD HEXBUS.101.TEST\n");
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; }); // while the drive works
}
