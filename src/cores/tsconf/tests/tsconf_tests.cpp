// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ZX Evolution with its local ROM and programs: each kind of medium, and states. Its hardware is tested by
// tests/roms/tsconf, which needs neither. The readers of .spg files are tested with bytes of our own.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/snapshot/spg/spg.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

const std::filesystem::path kPrograms = cores::testing::kLocalData / "tsconf";

// An .spg 1.0 with one block at &8000 of page 2.
Bytes program_file(const Bytes& block, int packing) {
  constexpr std::size_t kHeader = 0x400;
  constexpr std::size_t kUnit = 512;
  Bytes file(kHeader + (block.size() + kUnit - 1) / kUnit * kUnit);
  constexpr std::string_view kMagic = "SpectrumProg";
  std::ranges::copy(kMagic, file.begin() + 0x20);
  file[0x2C] = 0x10;
  file[0x30] = 0x00; // starts at &8000
  file[0x31] = 0x80;
  file[0x33] = 0x60; // its stack is at &6000
  file[0x35] = 0x02; // 14 MHz, no interrupts
  file[0x100] = 0x80;
  file[0x101] = static_cast<std::uint8_t>((packing << 6) | ((block.size() + kUnit - 1) / kUnit - 1));
  file[0x102] = 0x02;
  std::ranges::copy(block, file.begin() + kHeader);
  return file;
}

std::size_t colours(TestMachine& machine) {
  const auto view = machine.picture();
  return std::set<std::uint32_t>(view.begin(), view.end()).size();
}

} // namespace

TEST_CASE("SPG programs: the header, the blocks and MegaLZ", "[tsconf][snapshot]") {
  const Bytes plain{0xF3, 0x18, 0xFE};
  const auto program = devices::read_spg(program_file(plain, 0));
  CHECK(program.version == "1.0");
  CHECK(program.start == 0x8000);
  CHECK(program.stack == 0x6000);
  CHECK(program.speed == 2);
  REQUIRE(program.blocks.size() == 1);
  CHECK(program.blocks[0].page == 2);
  CHECK(program.blocks[0].offset == 0);
  CHECK(program.blocks[0].data[1] == 0x18);

  // A, B as it is, three bytes from two back, one from one back, the end
  const Bytes packed{'A', 0b1010'0000, 'B', 0xFE, 0b1110'1100, 0x00};
  const Bytes unpacked{'A', 'B', 'A', 'B', 'A', 'A'};
  CHECK(devices::unpack_megalz(packed, 16) == unpacked);
  CHECK(devices::read_spg(program_file(packed, 1)).blocks[0].data == unpacked);

  CHECK_FALSE(devices::is_spg(plain));
  CHECK_THROWS_AS(devices::read_spg(plain), std::runtime_error);
}

TEST_CASE("TS-Conf: programs start, plain and packed", "[tsconf][local]") {
  struct Program {
    const char* file;
    std::size_t least; // colours
  };
  for (const Program& program : {Program{"Digger.spg", 30}, Program{"mustang.spg", 15}, Program{"zenloops.spg", 20}}) {
    CAPTURE(program.file);
    TestMachine machine("tsconf", "evo");
    machine.insert_file("program", kPrograms / program.file);
    machine.run(300);
    CHECK(colours(machine) >= program.least);
  }
}

TEST_CASE("TS-Conf: TR-DOS and an SD card start", "[tsconf][local]") {
  TestMachine dos("tsconf", "evo");
  dos.insert_file("disk1", kPrograms / "COPTER.trd");
  dos.run(800);
  CHECK(colours(dos) >= 5);

  TestMachine card("tsconf", "evo");
  card.insert_file("sd", kPrograms / "wildcommander.img");
  card.press({"Key Left Shift"}, 60, 0);
  card.run(150);
  TestMachine without("tsconf", "evo"); // TR-DOS, as the key isn't held
  without.run(210);
  CHECK(card.picture() != without.picture());
  cores::testing::check_controls(card);
}

TEST_CASE("TS-Conf: states replay", "[tsconf][local]") {
  TestMachine machine("tsconf", "evo");
  machine.insert_file("program", kPrograms / "Digger.spg");
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    return frame > 200 && frame < 210 ? std::vector<std::string>{"Key 2"} : std::vector<std::string>{};
  });
}

TEST_CASE("TS-Conf: the mouse wheel axis is declared", "[tsconf][local]") {
  TestMachine machine("tsconf", "evo");
  const auto wheel = machine.session().controller().find_axis("Mouse Wheel");
  REQUIRE(wheel.has_value());
  auto input = machine.session().make_input();
  input.set_axis(wheel.value(), 5);
  machine.session().run_frame(input);
  const auto state = machine.session().save_state();
  machine.session().load_state(state);
  CHECK((machine.session().save_state() == state));
}
