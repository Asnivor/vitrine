// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/cosmac/cosmac_program.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

} // namespace

TEST_CASE("Intel HEX for the CDP1802", "[cosmac_program]") {
  const auto image =
      bytes(":03000000F81234BF\r\n:02000300ABCD83\r\n:0110000055 9A\r\n:00000001FF\r\n:0100000000FF\r\n");
  const CosmacProgram program = read_cosmac_program(image, "game.hex");
  CHECK(program.kind == CosmacProgramKind::MachineCode);
  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].address == 0);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xF8, 0x12, 0x34, 0xAB, 0xCD});
  CHECK(program.blocks[1].address == 0x1000);
  CHECK(program.end() == 0x1001);

  CHECK_THROWS_AS(read_cosmac_program(bytes(":10000000F8"), "a.hex"), std::runtime_error);
  CHECK_THROWS_AS(read_cosmac_program(bytes(":0000000zF8"), "a.hex"), std::runtime_error);
  CHECK_THROWS_AS(read_cosmac_program(bytes(":00000001FF"), "a.hex"), std::runtime_error);
}

TEST_CASE("A listing in hexadecimal", "[cosmac_program]") {
  const CosmacProgram program = read_cosmac_program(bytes(":0000 E8 F8 50\r\n:0003 A8 B8\n:0100 01\n"), "polka.ram");
  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xE8, 0xF8, 0x50, 0xA8, 0xB8});
  CHECK(program.blocks[1].address == 0x100);
}

TEST_CASE("Which kind of program a file is", "[cosmac_program]") {
  const std::vector<std::uint8_t> chip8 = {0x12, 0x25, 0x53};
  const std::vector<std::uint8_t> code = {0x90, 0xB1, 0xB2};
  CHECK(read_cosmac_program(chip8, "Invaders.CH8").kind == CosmacProgramKind::Chip8);
  CHECK(read_cosmac_program(chip8, "Invaders.ch8").blocks[0].address == 0x200);
  CHECK(read_cosmac_program(chip8, "Bombs.c8x").kind == CosmacProgramKind::Chip8X);
  CHECK(read_cosmac_program(chip8, "Bombs.c8x").blocks[0].address == 0x300);
  CHECK(read_cosmac_program(chip8, "Pong.bin").kind == CosmacProgramKind::Chip8);
  CHECK(read_cosmac_program(code, "Dragon.bin").kind == CosmacProgramKind::MachineCode);
  CHECK(read_cosmac_program(code, "Dragon.bin").blocks[0].address == 0);
  CHECK(read_cosmac_program(chip8, "test.ram").kind == CosmacProgramKind::MachineCode);
  CHECK_THROWS_AS(read_cosmac_program({}, "a.bin"), std::runtime_error);
}
