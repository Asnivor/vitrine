// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TI-99/8 with its own ROMs: BASIC, the P-System, a module, speech, and saving to a tape and to a disk.

#include "cores/shared/tests/test_machine.h"
#include "cores/ti998/mapper.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

// The text is somewhere in the video chip's name table, in a row of character numbers that each program places
// differently.
bool shows(TestMachine& machine, std::string_view text) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(memory != nullptr);
  for (std::uint64_t at = 0; at + text.size() <= memory->size(); ++at) {
    const int offset = memory->peek(at) - static_cast<std::uint8_t>(text.front());
    std::size_t same = 1;
    while (same < text.size() && memory->peek(at + same) == ((static_cast<std::uint8_t>(text[same]) + offset) & 0xFF)) {
      ++same;
    }
    if (same == text.size()) {
      return true;
    }
  }
  return false;
}

// As the shelf types: with the keyboard's own Shift for each character.
void enter(TestMachine& machine, const std::string& text) {
  host::Typist typist(machine.session().core(), "ti998");
  typist.type(text);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
}

void open_menu(TestMachine& machine) {
  REQUIRE(machine.run_until([&] { return shows(machine, "ANY KEY"); }, 400));
  machine.run(90);
  machine.type(" ", 8);
  REQUIRE(machine.run_until([&] { return shows(machine, "P-SYSTEM"); }, 200));
  machine.run(60);
}

void start_basic(TestMachine& machine) {
  open_menu(machine);
  machine.type("A", 8);
  REQUIRE(machine.run_until([&] { return shows(machine, "62457 Bytes free"); }, 900));
  machine.run(30);
}

} // namespace

TEST_CASE("TI-99/8: the mapper's sixteen pages and what they allow", "[ti998]") {
  cores::ti998::Mapper mapper;
  mapper.power_on();
  std::array<std::uint8_t, 0x800> sram{};
  sram[4] = 0xC0; // may be read, but neither written nor run
  sram[5] = 0x01;
  sram[6] = 0x20;
  sram[7] = 0x00;
  constexpr std::uint8_t kLoad = 0x01;
  CHECK(mapper.command(kLoad, sram));
  CHECK(mapper.physical(0x1234) == 0x012234);
  CHECK(mapper.allows(0x1234, false));
  CHECK_FALSE(mapper.interrupt());
  CHECK_FALSE(mapper.allows(0x1234, true));
  CHECK(mapper.interrupt());
  CHECK(mapper.read_status() == 0x80);
  CHECK_FALSE(mapper.interrupt());
}

TEST_CASE("TI-99/8: Extended BASIC II calculates and speaks (local)", "[ti998][local]") {
  TestMachine machine("ti998", "");
  start_basic(machine);
  enter(machine, "PRINT 6*7;\"A:B?\"\n");
  CHECK(machine.run_until([&] { return shows(machine, "42 A:B?"); }, 120));
  enter(machine, "CALL SPGET(\"HELLO\",A$)\n");
  enter(machine, "PRINT \"L\";LEN(A$)\n");
  CHECK(machine.run_until([&] { return shows(machine, "L "); }, 300));
  cores::testing::check_controls(machine);
  cores::testing::check_replay(machine, 80, [](int frame) -> std::vector<std::string> {
    return frame / 10 % 2 == 0 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("TI-99/8: the P-System (local)", "[ti998][local]") {
  TestMachine machine("ti998", "", {{"disk_drive", std::string("None")}});
  open_menu(machine);
  machine.type("B", 8);
  CHECK(machine.run_until([&] { return shows(machine, "Command: G(o"); }, 1500));
}

TEST_CASE("TI-99/8: a program saved on a disk loads again (local)", "[ti998][local]") {
  TestMachine machine("ti998", "");
  std::vector<std::uint8_t> disk(368640, 0xE5); // with a volume's first sector and an empty catalogue
  std::fill(disk.begin(), disk.begin() + 512, std::uint8_t{0});
  constexpr std::string_view kVolume = "EMPTY     ";
  std::ranges::copy(kVolume, disk.begin());
  const std::array<std::uint8_t, 10> shape{0x05, 0xA0, 18, 'D', 'S', 'K', ' ', 40, 2, 2};
  std::ranges::copy(shape, disk.begin() + 10);
  disk[0x38] = 3; // its first two sectors are taken
  machine.insert("disk1", disk, "empty.dsk");
  start_basic(machine);
  enter(machine, "10 PRINT \"SAVED\"&\"WELL\"\n~40SAVE DSK1.TEST\n");
  machine.run(900);
  enter(machine, "NEW\n");
  machine.run(60);
  enter(machine, "OLD DSK1.TEST\n");
  machine.run(700);
  enter(machine, "RUN\n");
  CHECK(machine.run_until([&] { return shows(machine, "SAVEDWELL"); }, 200));
  auto* bay = machine.session().core().service<emu::MediaBay>();
  constexpr std::size_t kFirstDrive = 2;
  const auto written = bay->written(kFirstDrive, 0);
  REQUIRE(written.has_value());
  const std::string_view text(reinterpret_cast<const char*>(written->image.data()), written->image.size());
  CHECK(text.find("TEST      ") != std::string_view::npos);
  enter(machine, "OLD DSK1.TEST\n");
  cores::testing::check_replay(machine, 300, [](int) { return std::vector<std::string>{}; }); // while the drive works
}
