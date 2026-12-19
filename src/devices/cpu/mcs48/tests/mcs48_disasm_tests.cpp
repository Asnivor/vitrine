// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mcs48/mcs48_disasm.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("8049 jumps and immediate operands", "[mcs48]") {
  using vitrine::devices::disassemble_mcs48;
  CHECK(disassemble_mcs48(0, 4, 9).text == "JMP 009h");
  CHECK(disassemble_mcs48(0x1FF, 0xEE, 0x34).text == "DJNZ R6,234h");
  CHECK(disassemble_mcs48(0, 0xBF, 0xAA).text == "MOV R7,#AAh");
  CHECK(disassemble_mcs48(0, 8, 0).length == 1);
}
